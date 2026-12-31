NYXAITH-Editor and engine notices
================================

The editor and engine code use the Mozilla Public License 2.0. See LICENSE in
the source tree or KROM-LICENSE.txt in the installed licenses directory.
The corresponding source must accompany a binary release or be available
from the release's source link. The upstream revision below identifies
the original core files. It does not include subsequent editor changes.

Graphics and models
  See NYXAITH-ASSETS.txt. Third-party assets have their own terms.

Upstream core source
  KROM, revision fe8ef3c5e8330b60a5ed53adb9d198a0afa06572, src/

Third-party components by build
  Dear ImGui           MIT                          DearImGui.txt
  meshoptimizer        MIT                          meshoptimizer.txt
  Zstandard decoder    BSD-3-Clause                 Zstandard.txt
  bc7enc and rgbcx     MIT option                   BC7Enc.txt
  DejaVu Sans (web)    Bitstream Vera and Arev      DejaVuSans.txt
  Vulkan headers       Apache-2.0                   Apache-2.0.txt
  cgltf (with jsmn)    MIT                          cgltf.txt
  stb_image,
  stb_truetype         MIT or Public Domain         stb.txt
  Jolt Physics         MIT                          JoltPhysics.txt
  miniaudio            Public Domain or MIT-0       miniaudio.txt
  Lucide (icon font)   ISC                          Lucide.txt
  SMAA lookup textures
  and shader code      MIT                          SMAA.txt

Shader compiler (Vulkan and DirectX 12 builds only, in tools/)
  DirectX Shader Compiler (dxc.exe, dxcompiler.dll)
                       University of Illinois/NCSA  DirectXShaderCompiler.txt
                       Open Source License, with
                       the notices of the third-party
                       code it contains
  dxil.dll, if present, is a Microsoft binary that is distributed with the
  DirectX Shader Compiler under Microsoft's own license terms.

Microsoft runtime components
  d3dcompiler_47.dll (DirectX 11 builds) and the Microsoft Visual C++ runtime
  DLLs (vcruntime140*.dll, msvcp140*.dll) are redistributable files from the
  Windows SDK and Visual Studio and are covered by Microsoft's license terms
  for those products.
