"""The lines added to the game's shaders must compile, and nothing else may change.
Needs the game's shaders, which are not in this repository: HYTALE_SHADERS is a folder of them."""
import itertools
import os
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SHADERS = Path(os.environ.get('HYTALE_SHADERS', '/nonexistent'))
KINDS = {'MapChunkVS': 1, 'DeferredFS': 2, 'SkyFS': 3, 'CloudsFS': 4, 'BasicFS': 5, 'Batcher2DFS': 6, 'MapChunkFS': 7, 'LightClusteredFS': 8}
VARIANTS = {'DeferredFS': ('USE_SKY_AMBIENT', 'USE_MOOD_FOG', 'USE_LINEAR_Z', 'USE_SSAO', 'USE_CLOUDS_SHADOWS', 'USE_DEFERRED_SHADOW', 'USE_SMOOTH_NEAR_MOOD_FOG_COLOR'),
            'MapChunkVS': ('ALPHA_BLEND', 'ALPHA_TEST', 'USE_MOOD_FOG', 'NEAR', 'USE_FOG', 'USE_SCENE_DATA_OVERRIDE', 'USE_SMOOTH_NEAR_MOOD_FOG_COLOR'),
            'MapChunkFS': ('ALPHA_BLEND', 'USE_FOG', 'USE_OIT', 'USE_SKY_AMBIENT', 'USE_CLUSTERED_LIGHTING', 'USE_SCENE_DATA_OVERRIDE'),
            'BasicFS': ('WRITE_ALPHA', 'USE_DISCARD', 'USE_COLOR_AND_OPACITY')}
COMMON = dict(USE_FOG=1, EFFECT_WIND=1, EFFECT_RIPPLE=2, EFFECT_ICE=3, EFFECT_WATER=4, EFFECT_WATERENVIRONMENTCOLOR=5,
              EFFECT_WATERENVIRONMENTTRANSITION=6, EFFECT_SLIME=7, EFFECT_LAVA=8, SHADING_FLAT=1, SHADING_FULLBRIGHT=2,
              SHADING_REFLECTIVE=3, MAX_NODES_COUNT=256)
MAIN = '''#include <stdio.h>
#include <stdlib.h>
#include "hook/shaders.h"
int main(int c, char **v) {
    static char text[1 << 20], extra[1 << 16];
    fread(text, 1, sizeof text - 1, stdin);
    FILE *f = fopen(v[1], "r");
    fread(extra, 1, sizeof extra - 1, f);
    int vertex = atoi(v[2]), kind = shader_kind(text, vertex);
    char *out = getenv("SEAMS") ? shader_seams(text) : shader_patch(text, kind, extra);
    fprintf(stderr, "%d %d %d", kind, vertex ? shader_mesh(text) : -1, out != NULL);
    fputs(out ? out : text, stdout);
    return c != 3;
}'''


def source(name):
    text = (SHADERS / name).read_text()
    return re.sub(r'^\s*#include "([^"]+)"', lambda m: source(m[1]), text, flags=re.M)


class Pieces(unittest.TestCase):
    def test_the_same_quarters_on_both_sides(self):
        """What the worker writes for a piece of a model is what the shader reads."""
        table = [re.search(r'span\[10\].*?;', (ROOT / name).read_text())[0].split('=', 1)[1]
                 for name in ('src/horizons/voxels.c', 'files/horizons/voxel.vert')]
        mine, shader = (re.findall(r'(\d), ?(\d)', text) for text in table)
        self.assertEqual(len(mine), 10)
        self.assertEqual(mine, shader)


@unittest.skipUnless(shutil.which('glslangValidator') and SHADERS.is_dir(), 'needs glslangValidator and HYTALE_SHADERS')
class Shaders(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        folder = tempfile.TemporaryDirectory()
        cls.addClassCleanup(folder.cleanup)
        cls.tool = Path(folder.name, 'patch')
        # The lighting gets the interface for other mods as well.
        cls.lines = [ROOT / 'files/horizons/game.glsl', Path(folder.name, 'both.glsl')]
        cls.lines[1].write_text(cls.lines[0].read_text() + (ROOT / 'files/horizons/interface.glsl').read_text())
        Path(folder.name, 'main.c').write_text(MAIN)
        subprocess.run(['cc', '-std=gnu11', '-w', '-I', ROOT / 'src', Path(folder.name, 'main.c'), ROOT / 'src/hook/shaders.c', '-o', cls.tool], check=True)

    def patch(self, text, vertex):
        run = subprocess.run([self.tool, self.lines[int('getSSAOValue(' in text and not vertex)], str(int(vertex))], input=text, text=True, capture_output=True, check=True)
        return [int(n) for n in run.stderr.split()], run.stdout

    def compiles(self, text, vertex):
        return subprocess.run(['glslangValidator', '--stdin', '-S', 'vert' if vertex else 'frag'], input=text, text=True, capture_output=True)

    def test_only_these_shaders_are_recognised(self):
        for path in SHADERS.glob('*[FV]S.glsl'):
            (kind, _, patched), _ = self.patch(source(path.name), path.stem.endswith('VS'))
            # The one for blocks is only water with ALPHA_BLEND.
            self.assertEqual(kind, 0 if path.stem == 'MapChunkFS' else KINDS.get(path.stem, 0), path.stem)
            self.assertEqual(patched, int(0 < kind < 6), path.stem)

    def test_every_variant_compiles(self):
        for name in KINDS:
            if name in ('Batcher2DFS', 'LightClusteredFS'):
                continue
            vertex, compiled, meshes = name.endswith('VS'), 0, set()
            for values in itertools.product((0, 1), repeat=len(VARIANTS.get(name, ('USE_MOOD_FOG',)))):
                flags = {**COMMON, **dict(zip(VARIANTS.get(name, ('USE_MOOD_FOG',)), values))}
                if vertex or name == 'MapChunkFS':
                    flags.update(DEFERRED=1 - flags['ALPHA_BLEND'], USE_COMPRESSED_POSITION=1)
                text = source(name + '.glsl').replace('#version 410 core', '#version 410 core\n' + ''.join(
                    f'#define {k} {v}\n' for k, v in flags.items()), 1)
                if self.compiles(text, vertex).returncode:
                    continue  # not a combination of the game's
                (kind, mesh, patched), result = self.patch(text, vertex)
                preview = flags.get('USE_SCENE_DATA_OVERRIDE', 0)
                self.assertEqual(patched, int(not preview and (name != 'MapChunkFS' or flags['ALPHA_BLEND'])), (name, flags))
                self.assertEqual(mesh >= 0, bool(vertex and not preview))
                meshes.add(mesh)
                answer = self.compiles(result, vertex)
                self.assertEqual(answer.returncode, 0, (name, flags, answer.stdout))
                if name == 'DeferredFS':
                    self.assertIn('hasBloom ? 0.0 : sunOcclusion', result)
                    self.assertIn('HORIZON_HAS_CASCADES', result.split('// Hytale Horizon adds')[0])
                compiled += 1
            self.assertGreater(compiled, 0, name)
            if vertex:
                self.assertEqual(meshes, {-1, 0, 1, 2})


    def test_block_textures_without_anisotropic_filtering(self):
        os.environ['SEAMS'] = '1'
        self.addCleanup(os.environ.pop, 'SEAMS')
        for path in SHADERS.glob('*[FV]S.glsl'):
            (_, _, patched), _ = self.patch(source(path.name), path.stem.endswith('VS'))
            self.assertEqual(patched, int(path.stem == 'MapChunkFS'), path.stem)
        for animated, tested, near in itertools.product((0, 1), repeat=3):
            flags = {**COMMON, 'DEFERRED': 1, 'ALPHA_BLEND': 0, 'ANIMATED': animated, 'ALPHA_TEST': tested, 'NEAR': near}
            text = source('MapChunkFS.glsl').replace('#version 410 core', '#version 410 core\n' + ''.join(
                f'#define {k} {v}\n' for k, v in flags.items()), 1)
            if self.compiles(text, 0).returncode:
                continue
            answer = self.compiles(self.patch(text, 0)[1], 0)
            self.assertEqual(answer.returncode, 0, (flags, answer.stdout))


if __name__ == '__main__':
    unittest.main()
