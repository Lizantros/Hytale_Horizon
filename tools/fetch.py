#!/usr/bin/env python3
"""Downloads what the build needs and this repository does not carry: NVIDIA's DLSS headers and frame
generation library, and Khronos' Vulkan headers. Every file is pinned to a revision and a SHA-256.
NVIDIA's license comes with them; read it before you pass its library on."""
import hashlib
import os
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCES = {
    ('NVIDIA/DLSS', '9981c6350dc58c0ce21f024fd65e31e851c31689', 'third_party/DLSS'): {
        'LICENSE.txt':
            'd4216e39ebef5f9b50a6712ebb37beeb5379862a67733a9999c651f21592aaf0',
        'include/nvsdk_ngx_defs.h':
            'ea23f33497cd274860d1c25a97644fce807dcb0037c594547203343103fad03e',
        'include/nvsdk_ngx_defs_vk.h':
            '0a24d0861ace7d6b9362a67b7f08bea1b33ea123c5ce730b19133de8a891d031',
        'include/nvsdk_ngx_defs_dlssg.h':
            'c29765ab9e0125f9d724ae9811cc2abe03738d17486ec8eee80d78a1504549e1',
        'include/nvsdk_ngx_params.h':
            '943bc8cc5cdae03b6303016fbad3183636f2335ae27a2d18776798c3b4efabbc',
        'include/nvsdk_ngx_params_dlssg.h':
            'c24fa5aa68ffa2808c828b75cfa32843f1606f80a145f84055ac450d7e6c74ad',
        'lib/Linux_x86_64/rel/libnvidia-ngx-dlssg.so.310.9.16':
            '574839cae01c835de4d5845c36ca9cf75361f8160bd52397142c36a24e29e6f7',
    },
    ('KhronosGroup/Vulkan-Headers', 'acbb9391c0a597272800cd3f4363661c00a27c77', 'third_party/vulkan'): {
        'LICENSE.md':
            '95ad366d23fadf701d355bc45fb8b82ae2d700239471d35d41286ac3b08ff903',
        'include/vulkan/vulkan.h':
            'ace769f4cd4c69a846c1778be95bfcd326038c8adc7630584ba33bcadd2f70a5',
        'include/vulkan/vk_platform.h':
            'a2cd9085c66776845d2524c3b0e73ccf4827ba046aa6f676c4b8ddbed47d6552',
        'include/vulkan/vulkan_core.h':
            'f331fc8209888d4a6b24d23a6a7baef94d534491ecd3aa0493e4583e505578f0',
        'include/vk_video/vulkan_video_codec_av1std.h':
            '83bc45ed585e664ccd57f112ad0eaf2a83c12276bf5a30081ae9e742b8ffeb6c',
        'include/vk_video/vulkan_video_codec_av1std_decode.h':
            'e37184b12c11fe5c4990133040158c0e5ecdbafc52285880276cddee6aecb8d5',
        'include/vk_video/vulkan_video_codec_av1std_encode.h':
            'c0388defe123f7e5fc02908d6ba868f58479a323da31d8e825b5fe2ac0523acb',
        'include/vk_video/vulkan_video_codec_h264std.h':
            '072e863dd05e8151b9e0f5b18a4cb52acbe618079b4ace71e3b60cce1ec9ccbc',
        'include/vk_video/vulkan_video_codec_h264std_decode.h':
            'e401c6aea14f2e5d33cc8215d6a6725a9a6659e266a4f0b371c91d2a4cbde505',
        'include/vk_video/vulkan_video_codec_h264std_encode.h':
            '30ef5fc7be25aec0fbebde8c4908d631690f2063d33c10ccea9edaa2ed0d728a',
        'include/vk_video/vulkan_video_codec_h265std.h':
            'ba1668e412d3483d945fc3707e3b25b30c0c43ffd347d9b8b536a1cc622000a8',
        'include/vk_video/vulkan_video_codec_h265std_decode.h':
            '2da3a4c697f9b0b75a11181880e082ab13553ed5d915782c841e01be4793dfb0',
        'include/vk_video/vulkan_video_codec_h265std_encode.h':
            'bbc4a232434a2268c3689a676a488a13bf1912bfa4ff9aeb3a54077905316bd1',
        'include/vk_video/vulkan_video_codec_vp9std.h':
            '1c33ed11eda1225ba52250221378930129b9c78c4aecc91bb368fa3d00f9cf36',
        'include/vk_video/vulkan_video_codec_vp9std_decode.h':
            '37d5b7847a9dda12480ea6b27dfedb4c509eb61b91090b5b119a12bbb5c5b190',
        'include/vk_video/vulkan_video_codecs_common.h':
            '3fc937e75411bf82fd8dfaa721b07b2bb53307c891a347cc010d4747ce28f971',
    },
}


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest() if path.is_file() else None


def main():
    for (repository, revision, folder), files in SOURCES.items():
        for name, expected in files.items():
            target = ROOT / folder / name
            if name.startswith('lib/'):  # goes with the mod, not with the build
                target = ROOT / 'files/dlss' / Path(name).name
            if digest(target) == expected:
                continue
            print('Downloading', name, flush=True)
            target.parent.mkdir(parents=True, exist_ok=True)
            fresh = target.with_name(target.name + '.new')
            url = f'https://raw.githubusercontent.com/{repository}/{revision}/{name}'
            with urllib.request.urlopen(url, timeout=120) as answer:
                fresh.write_bytes(answer.read())
            if digest(fresh) != expected:
                fresh.unlink()
                raise SystemExit(f'{name} is not the expected file')
            os.replace(fresh, target)
    text = ROOT / 'third_party/DLSS/LICENSE.txt'
    (ROOT / 'files/dlss/NVIDIA-DLSS-LICENSE.txt').write_bytes(text.read_bytes())


if __name__ == '__main__':
    main()
