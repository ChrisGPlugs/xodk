// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

//! Runs XODK's GP DSP program frame by frame on the build machine, for tests/apu_effects_host.
//!
//! usage: dsp_frame_runner SCENARIO
//!
//! The scenario is a text file of commands, one a line (`#` starts a comment; numbers are decimal, 0x... or $...):
//!   program FILE              load a program (dsp56300-asm's LOD text) into P memory
//!   write X|Y ADDRESS VALUE   a host write into the GP's X or Y memory (as the driver makes through the GP's window)
//!   input FILE                MIXBUF input: frames of 1024 32-bit words (32 mixbins of 32 samples, the 24-bit value
//!                             in the low bits), one a frame from the next `run` on; zeros once the file is used up
//!   scratch OFFSET FILE       copy a file into scratch memory at OFFSET
//!   boot                      run the program's start-up, until its first yield
//!   started                   fail unless X:$0000 holds XODK's program id
//!   run FRAMES                run FRAMES frames: MIXBUF filled, the start-frame flag raised, run until the program yields
//!   commit                    a commit: X:$0003 = X:$0004 + 1, run frames until the program has taken it
//!   record FILE               from now on, write each frame's cycles (u32) and OUTPUT (64 words from the program's
//!                             OUTPUT_LEFT symbol, i32) to FILE
//!   dump X|Y ADDRESS COUNT FILE        write memory words (i32, sign-extended) to FILE
//!   dumpscratch OFFSET BYTES FILE      write scratch memory to FILE
//!   fifo FILE                 write everything the program wrote to GP output FIFO 0 so far to FILE
//!
//! What is modelled: X RAM $0000-$0FFF, MIXBUF X:$1400-$17FF, Y RAM $0000-$07FF, P RAM $0000-$0FFF; the yield
//! (X:$FFFFC4), the status register (X:$FFFFC5: start frame bit 1, DMA end of list bit 7, write 1s to clear); the DMA
//! engine (X:$FFFFD4-$FFFFD6), which runs a list at once when started; scratch memory (16 MiB, offsets as the program
//! gives them, no page table); output FIFO 0 (collected). At the end it prints the frames run and the cycles a frame
//! took (from the start-frame flag to the yield: the emulator's cycle count, after the DSP56300 Family Manual's
//! instruction timing), and fails when the program stopped at an exception.

use std::ffi::c_void;
use std::fs;
use std::io::Write;
use std::process::ExitCode;

use dsp56300_emu::core::{DspState, MemoryMap, MemoryRegion, RegionKind};
use dsp56300_emu::jit::JitEngine;

const X_WORDS: usize = 0x1000;
const Y_WORDS: usize = 0x800;
const P_WORDS: usize = 0x1000;
const MIXBUF_START: u32 = 0x1400;
const MIXBUF_WORDS: usize = 0x400;
const PERIPHERAL_START: u32 = 0xFFFF80;
const SCRATCH_BYTES: usize = 16 << 20;
const FRAME_CYCLE_LIMIT: i32 = 2_000_000;
const PROGRAM_ID: u32 = 0x584F44;

const YIELD: u32 = 0xFFFFC4;
const STATUS: u32 = 0xFFFFC5;
const STATUS_START_FRAME: u32 = 1 << 1;
const STATUS_DMA_END: u32 = 1 << 7;
const DMA_NEXT_BLOCK: u32 = 0xFFFFD4;
const DMA_START_BLOCK: u32 = 0xFFFFD5;
const DMA_CONTROL: u32 = 0xFFFFD6;
const DMA_END_OF_LIST: u32 = 1 << 14;

/// The GP's surroundings: memory, peripherals, scratch memory and the output FIFO.
struct Machine {
    x: Vec<u32>,
    y: Vec<u32>,
    p: Vec<u32>,
    mixbuf: Vec<u32>,
    scratch: Vec<u8>,
    fifo: Vec<u8>,
    status: u32,
    dma_next: u32,
    dma_start: u32,
    yielded: bool,
    dsp: *mut DspState,
    error: Option<String>,
}

impl Machine {
    fn read_dsp(&self, address: u32) -> u32 {
        let address = address as usize;
        if address < 0x1000 {
            self.x[address]
        } else if (0x1400..0x1800).contains(&address) {
            self.mixbuf[address - 0x1400]
        } else if (0x1800..0x2000).contains(&address) {
            self.y[address - 0x1800]
        } else if (0x2800..0x3800).contains(&address) {
            self.p[address - 0x2800]
        } else {
            0
        }
    }

    fn write_dsp(&mut self, address: u32, value: u32) -> bool {
        let value = value & 0xFFFFFF;
        let address = address as usize;
        if address < 0x1000 {
            self.x[address] = value;
        } else if (0x1400..0x1800).contains(&address) {
            self.mixbuf[address - 0x1400] = value;
        } else if (0x1800..0x2000).contains(&address) {
            self.y[address - 0x1800] = value;
        } else if (0x2800..0x3800).contains(&address) {
            self.p[address - 0x2800] = value;
        } else {
            return false;
        }
        true
    }

    /// Runs the DMA list from dma_next until a block whose next word has the end-of-list flag.
    fn run_dma(&mut self) {
        let mut blocks = 0;
        while self.dma_next & DMA_END_OF_LIST == 0 {
            blocks += 1;
            if blocks > 256 {
                self.error = Some("DMA list longer than 256 blocks (a loop?)".to_string());
                break;
            }
            let block = self.dma_next & 0x3FFF;
            let word = |offset: u32| self.read_dsp(block + offset);
            let (next, control, count, dsp_address, offset, base, size) =
                (word(0), word(1), word(2), word(3), word(4), word(5), word(6) + 1);
            self.dma_next = next;
            if let Err(problem) = self.transfer(control, count, dsp_address, offset, base, size) {
                self.error = Some(format!("DMA block at ${block:04X}: {problem}"));
                break;
            }
        }
        self.status |= STATUS_DMA_END;
    }

    fn transfer(&mut self, control: u32, count: u32, dsp_address: u32, offset: u32, base: u32, size: u32) -> Result<(), String> {
        let interleaved = control & 1 != 0;
        let to_buffer = control & 2 != 0;
        let buffer = (control >> 5) & 0xF;
        let format = (control >> 10) & 7;
        if control & 0x200C != 0 {
            return Err(format!("unknown control bits in {control:06X}"));
        }
        let item_bytes = match format {
            1 => 2,
            2 | 6 => 4,
            _ => return Err(format!("format {format} not modelled")),
        };
        let (channels, samples) = if interleaved { ((count & 0xF) + 1, count >> 4) } else { (1, count) };
        let words = channels * samples;
        // DSP word order: interleaved transfers take channel c's sample s at dsp_address + c * samples + s.
        let dsp_word = |index: u32| {
            if interleaved {
                let channel = index % channels;
                let sample = index / channels;
                dsp_address + channel * samples + sample
            } else {
                dsp_address + index
            }
        };
        let encode = |value: u32| -> Vec<u8> {
            match format {
                1 => ((value >> 8) as u16).to_le_bytes().to_vec(),
                2 => (value << 8).to_le_bytes().to_vec(),
                _ => (value & 0xFFFFFF).to_le_bytes().to_vec(),
            }
        };
        let decode = |bytes: &[u8]| -> u32 {
            match format {
                1 => (u16::from_le_bytes([bytes[0], bytes[1]]) as u32) << 8,
                2 => u32::from_le_bytes([bytes[0], bytes[1], bytes[2], bytes[3]]) >> 8,
                _ => u32::from_le_bytes([bytes[0], bytes[1], bytes[2], bytes[3]]) & 0xFFFFFF,
            }
        };
        // The byte position in scratch of item index (circular buffers wrap inside base .. base + size).
        let scratch_position = |index: u32| -> Result<usize, String> {
            let position = match buffer {
                0xE => {
                    if offset >= size {
                        return Err(format!("circular offset {offset} >= size {size}"));
                    }
                    base as usize + ((offset as usize + index as usize * item_bytes) % size as usize)
                }
                0xF => base as usize + offset as usize + index as usize * item_bytes,
                _ => return Err(format!("buffer {buffer} is not scratch")),
            };
            if position + item_bytes > SCRATCH_BYTES {
                return Err(format!("scratch position {position} past the end"));
            }
            Ok(position)
        };
        if to_buffer {
            for index in 0..words {
                let value = self.read_dsp(dsp_word(index));
                let bytes = encode(value);
                if buffer <= 3 {
                    if buffer != 0 {
                        return Err(format!("output FIFO {buffer} not modelled"));
                    }
                    self.fifo.extend_from_slice(&bytes);
                } else {
                    let position = scratch_position(index)?;
                    self.scratch[position..position + item_bytes].copy_from_slice(&bytes);
                }
            }
        } else {
            if interleaved || buffer <= 3 {
                return Err("input from a FIFO or interleaved input not modelled".to_string());
            }
            for index in 0..words {
                let position = scratch_position(index)?;
                let value = decode(&self.scratch[position..position + item_bytes]);
                if !self.write_dsp(dsp_word(index), value) {
                    return Err(format!("DSP address ${:04X} outside memory", dsp_word(index)));
                }
            }
        }
        Ok(())
    }
}

unsafe extern "C" fn read_peripheral(opaque: *mut c_void, address: u32) -> u32 {
    let machine = unsafe { &mut *(opaque as *mut Machine) };
    match address {
        STATUS => machine.status,
        DMA_NEXT_BLOCK => machine.dma_next,
        DMA_START_BLOCK => machine.dma_start,
        DMA_CONTROL => 1 << 5,
        _ => 0,
    }
}

unsafe extern "C" fn write_peripheral(opaque: *mut c_void, address: u32, value: u32) {
    let machine = unsafe { &mut *(opaque as *mut Machine) };
    match address {
        YIELD => {
            if value & 1 != 0 {
                machine.yielded = true;
                // The run loop returns at the end of this instruction's block.
                unsafe {
                    (*machine.dsp).halt_requested = true;
                    (*machine.dsp).exit_requested = true;
                }
            }
        }
        STATUS => machine.status &= !value,
        DMA_NEXT_BLOCK => machine.dma_next = value,
        DMA_START_BLOCK => machine.dma_start = value,
        DMA_CONTROL => {
            if value & 7 == 1 {
                machine.run_dma();
            }
        }
        _ => {}
    }
}

fn parse_number(text: &str) -> Result<u64, String> {
    let parsed = if let Some(hex) = text.strip_prefix("0x").or_else(|| text.strip_prefix('$')) {
        u64::from_str_radix(hex, 16)
    } else {
        text.parse::<u64>()
    };
    parsed.map_err(|_| format!("not a number: {text}"))
}

fn sign_extend(value: u32) -> i32 {
    ((value << 8) as i32) >> 8
}

struct Runner {
    machine: Box<Machine>,
    dsp: Box<DspState>,
    jit: JitEngine,
    input: Vec<u32>,
    input_frame: usize,
    record: Option<fs::File>,
    frames: u64,
    cycles: Vec<u32>,
    output: usize,
}

impl Runner {
    fn new() -> Runner {
        let mut machine = Box::new(Machine {
            x: vec![0; X_WORDS],
            y: vec![0; Y_WORDS],
            p: vec![0; P_WORDS],
            mixbuf: vec![0; MIXBUF_WORDS],
            scratch: vec![0; SCRATCH_BYTES],
            fifo: Vec::new(),
            status: 0,
            dma_next: 0,
            dma_start: 0,
            yielded: false,
            dsp: std::ptr::null_mut(),
            error: None,
        });
        let opaque = &mut *machine as *mut Machine as *mut c_void;
        let buffer = |words: &mut Vec<u32>| RegionKind::Buffer { base: words.as_mut_ptr(), offset: 0 };
        let map = MemoryMap {
            x_regions: vec![
                MemoryRegion { start: 0, end: X_WORDS as u32, kind: buffer(&mut machine.x) },
                MemoryRegion { start: MIXBUF_START, end: MIXBUF_START + MIXBUF_WORDS as u32, kind: buffer(&mut machine.mixbuf) },
                MemoryRegion {
                    start: PERIPHERAL_START,
                    end: 0x1000000,
                    kind: RegionKind::Callback { opaque, read_fn: read_peripheral, write_fn: write_peripheral },
                },
            ],
            y_regions: vec![MemoryRegion { start: 0, end: Y_WORDS as u32, kind: buffer(&mut machine.y) }],
            p_regions: vec![MemoryRegion { start: 0, end: P_WORDS as u32, kind: buffer(&mut machine.p) }],
        };
        let mut dsp = Box::new(DspState::new(map));
        machine.dsp = &mut *dsp as *mut DspState;
        Runner { machine, dsp, jit: JitEngine::new(P_WORDS), input: Vec::new(), input_frame: 0, record: None, frames: 0, cycles: Vec::new(), output: 0x800 }
    }

    /// Runs until the program yields; returns the cycles it took.
    fn run_until_yield(&mut self) -> Result<u32, String> {
        self.machine.yielded = false;
        let start = self.dsp.cycle_count;
        let mut spent = 0;
        while !self.machine.yielded {
            self.dsp.halt_requested = false;
            self.dsp.run(&mut self.jit, 1000);
            spent += 1000;
            if let Some(error) = &self.machine.error {
                return Err(error.clone());
            }
            if spent > FRAME_CYCLE_LIMIT {
                return Err(format!("no yield in {FRAME_CYCLE_LIMIT} cycles (pc ${:04X})", self.dsp.pc));
            }
        }
        self.dsp.halt_requested = false;
        let error_vector = self.machine.x[0x000D];
        if error_vector != 0 {
            return Err(format!("the program stopped at exception vector ${error_vector:02X}"));
        }
        Ok(self.dsp.cycle_count.wrapping_sub(start))
    }

    fn run_frame(&mut self) -> Result<(), String> {
        let first = self.input_frame * MIXBUF_WORDS;
        for index in 0..MIXBUF_WORDS {
            self.machine.mixbuf[index] = self.input.get(first + index).copied().unwrap_or(0) & 0xFFFFFF;
        }
        self.input_frame += 1;
        self.machine.status |= STATUS_START_FRAME;
        let cycles = self.run_until_yield()?;
        self.frames += 1;
        self.cycles.push(cycles);
        if let Some(file) = &mut self.record {
            let mut bytes = cycles.to_le_bytes().to_vec();
            for index in self.output..self.output + 0x40 {
                bytes.extend_from_slice(&sign_extend(self.machine.x[index]).to_le_bytes());
            }
            file.write_all(&bytes).map_err(|error| error.to_string())?;
        }
        Ok(())
    }

    fn load_program(&mut self, path: &str) -> Result<(), String> {
        let text = fs::read_to_string(path).map_err(|error| format!("{path}: {error}"))?;
        for line in text.lines() {
            let parts: Vec<&str> = line.split_whitespace().collect();
            if parts.len() == 3 && parts[0] == "I" && parts[2] == "OUTPUT_LEFT" {
                self.output = usize::from_str_radix(parts[1], 16).map_err(|error| error.to_string())?;
            }
            if parts.len() != 3 || parts[0] != "P" {
                continue;
            }
            let address = u32::from_str_radix(parts[1], 16).map_err(|error| error.to_string())? as usize;
            let word = u32::from_str_radix(parts[2], 16).map_err(|error| error.to_string())?;
            if address >= 0x800 {
                return Err(format!("P:${address:04X} is past what the GP's boot loader loads"));
            }
            self.machine.p[address] = word;
        }
        self.dsp.pc = 0;
        Ok(())
    }

    fn command(&mut self, words: &[&str]) -> Result<(), String> {
        let number = |index: usize| -> Result<u64, String> { parse_number(words.get(index).ok_or("missing argument")?) };
        match words[0] {
            "program" => self.load_program(words[1]),
            "write" => {
                let address = number(2)? as usize;
                let value = number(3)? as u32 & 0xFFFFFF;
                match words[1] {
                    "X" | "x" if address < X_WORDS => self.machine.x[address] = value,
                    "X" | "x" if (0x1400..0x1800).contains(&address) => self.machine.mixbuf[address - 0x1400] = value,
                    "Y" | "y" if address < Y_WORDS => self.machine.y[address] = value,
                    _ => return Err(format!("cannot write {} ${address:04X}", words[1])),
                }
                Ok(())
            }
            "input" => {
                let bytes = fs::read(words[1]).map_err(|error| format!("{}: {error}", words[1]))?;
                self.input = bytes.chunks_exact(4).map(|word| u32::from_le_bytes([word[0], word[1], word[2], word[3]])).collect();
                self.input_frame = 0;
                Ok(())
            }
            "scratch" => {
                let offset = number(1)? as usize;
                let bytes = fs::read(words[2]).map_err(|error| format!("{}: {error}", words[2]))?;
                if offset + bytes.len() > SCRATCH_BYTES {
                    return Err("scratch file too large".to_string());
                }
                self.machine.scratch[offset..offset + bytes.len()].copy_from_slice(&bytes);
                Ok(())
            }
            "boot" => {
                // The program runs its start-up, then yields: frame 0.
                self.run_until_yield()?;
                Ok(())
            }
            "started" => {
                if self.machine.x[0] != PROGRAM_ID {
                    return Err(format!("no program id after start-up (X:$0000 = ${:06X})", self.machine.x[0]));
                }
                Ok(())
            }
            "run" => {
                for _ in 0..number(1)? {
                    self.run_frame()?;
                }
                Ok(())
            }
            "commit" => {
                let request = (self.machine.x[4] + 1) & 0xFFFFFF;
                self.machine.x[3] = request;
                for _ in 0..4 {
                    self.run_frame()?;
                    if self.machine.x[4] == request {
                        return Ok(());
                    }
                }
                Err("the commit was not taken in 4 frames".to_string())
            }
            "record" => {
                self.record = Some(fs::File::create(words[1]).map_err(|error| format!("{}: {error}", words[1]))?);
                Ok(())
            }
            "dump" => {
                let address = number(2)? as usize;
                let count = number(3)? as usize;
                let mut bytes = Vec::new();
                for index in address..address + count {
                    let value = match words[1] {
                        "X" | "x" => self.machine.read_dsp(index as u32),
                        _ => self.machine.y.get(index).copied().unwrap_or(0),
                    };
                    bytes.extend_from_slice(&sign_extend(value).to_le_bytes());
                }
                fs::write(words[4], bytes).map_err(|error| format!("{}: {error}", words[4]))
            }
            "dumpscratch" => {
                let offset = number(1)? as usize;
                let count = number(2)? as usize;
                fs::write(words[3], &self.machine.scratch[offset..offset + count]).map_err(|error| format!("{}: {error}", words[3]))
            }
            "fifo" => fs::write(words[1], &self.machine.fifo).map_err(|error| format!("{}: {error}", words[1])),
            other => Err(format!("unknown command {other}")),
        }
    }
}

fn main() -> ExitCode {
    let arguments: Vec<String> = std::env::args().collect();
    if arguments.len() != 2 {
        eprintln!("usage: dsp_frame_runner SCENARIO");
        return ExitCode::from(2);
    }
    let scenario = match fs::read_to_string(&arguments[1]) {
        Ok(text) => text,
        Err(error) => {
            eprintln!("{}: {error}", arguments[1]);
            return ExitCode::from(2);
        }
    };
    let mut runner = Runner::new();
    for (number, line) in scenario.lines().enumerate() {
        let line = line.split('#').next().unwrap_or("").trim();
        if line.is_empty() {
            continue;
        }
        let words: Vec<&str> = line.split_whitespace().collect();
        if let Err(error) = runner.command(&words) {
            eprintln!("dsp_frame_runner: line {}: {line}: {error}", number + 1);
            return ExitCode::from(1);
        }
    }
    if !runner.cycles.is_empty() {
        let total: u64 = runner.cycles.iter().map(|&cycles| cycles as u64).sum();
        let largest = runner.cycles.iter().max().copied().unwrap_or(0);
        let smallest = runner.cycles.iter().min().copied().unwrap_or(0);
        println!("frames {} cycles min {smallest} mean {} max {largest}", runner.frames, total / runner.cycles.len() as u64);
    }
    ExitCode::SUCCESS
}
