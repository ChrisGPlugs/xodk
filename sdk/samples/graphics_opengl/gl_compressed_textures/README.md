gl_compressed_textures
======================

![screenshot](screenshot.png)

Textures kept as DXT (S3TC) blocks, which the GPU decodes as it samples them: a quarter or an eighth of the memory and
bandwidth of A8R8G8B8.
- **Made at build time:** the pictures in `textures/` are listed in the Makefile's `XODK_TEXTURES`, so the build
  compresses each into a DDS file with all its mipmap levels (`bin/texture_compressor`): the stone floor is opaque
  (DXT1), the leaves are cut out (DXT1 with one-bit alpha), the stained glass has smooth alpha (DXT5). The title reads
  them with `image::LoadDDS` and hands the blocks to OpenGL with `gl::UploadCompressedImage`: nothing is decoded or
  compressed on the console.
- **Made at run time:** the sky's six cube map faces are drawn at start-up and compressed on the console with
  `image::CompressCubeMap` (fast mode), then uploaded the same way.
- **On screen:** each texture's memory against A8R8G8B8 with its mipmaps, and how long the DDS loads and the sky's
  compression took. The floor reaches the horizon, where only the mipmaps keep its stones from shimmering.

**Controls:** A switches the mipmaps off and on (GL_LINEAR against trilinear), BACK (or Escape) ends the title.

Written for XODK. Font: Roboto (Copyright 2011 The Roboto Project Authors,
[OFL-1.1](https://github.com/googlefonts/roboto-classic)), built into the XBE.
