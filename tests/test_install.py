"""Installing and uninstalling, in a made-up game folder."""
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SDL = Path('/usr/lib/libSDL3.so.0')


@unittest.skipUnless((ROOT / 'build/libhorizon.so').is_file() and SDL.is_file(), 'needs a build and SDL3')
class Install(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.client = Path(folder.name, 'Client')
        self.client.mkdir()
        (self.client / 'HytaleClient').write_text('')
        self.library = self.client / 'libSDL3.so'
        self.original = self.client / 'libSDL3.horizon-original.so'
        self.library.write_bytes(SDL.read_bytes())

    def run_it(self, *more, ok=True):
        result = subprocess.run([sys.executable, ROOT / 'tools/install.py', '--client', self.client, *more], stdin=subprocess.DEVNULL, capture_output=True, text=True)
        self.assertEqual(result.returncode == 0, ok, result.stdout + result.stderr)
        return result.stdout + result.stderr

    def test_there_and_back(self):
        saved = self.client / 'old/world'
        saved.mkdir(parents=True)
        (saved / 'a').write_text('terrain')
        for _ in range(2):  # again, as after a new build
            self.run_it('--terrain', saved.parent)
            self.assertEqual(self.library.read_bytes(), (ROOT / 'build/libhorizon.so').read_bytes())
            self.assertEqual(self.original.read_bytes(), SDL.read_bytes())
        self.assertEqual((self.client / '.horizon/horizons/world/a').read_text(), 'terrain')
        self.assertTrue((self.client / '.horizon/files/horizons/game.glsl').is_file())
        self.assertTrue((saved / 'a').is_file())
        self.run_it('--uninstall')
        self.assertEqual(self.library.read_bytes(), SDL.read_bytes())
        self.assertFalse(self.original.exists())
        self.assertTrue((self.client / '.horizon/horizons/world/a').is_file())

    def test_a_game_update_wins_over_the_old_copy(self):
        self.run_it()
        newer = SDL.read_bytes() + b'update'
        self.library.write_bytes(newer)
        self.run_it()
        self.assertEqual(self.original.read_bytes(), newer)

    @unittest.skipUnless((ROOT / 'build/framegen').is_dir(), 'needs ./build.sh --frame-generation')
    def test_frame_generation_is_a_choice_that_stays(self):
        part = self.client / '.horizon/framegen/horizon-framegen.so'
        self.run_it()
        self.assertFalse(part.exists())
        self.run_it('--frame-generation')
        self.assertTrue(part.is_file())
        self.run_it()
        self.assertTrue(part.is_file())
        self.run_it('--no-frame-generation')
        self.assertFalse(part.parent.exists())
        (self.client / '.horizon/files/dlss').mkdir()  # an earlier version always had it
        self.run_it()
        self.assertTrue(part.is_file())

    def test_another_mod_is_left_alone(self):
        self.library.write_bytes(b'AURORA_SDL_PROXY_V1')
        self.assertIn('Aurora', self.run_it(ok=False))
        self.assertEqual(self.library.read_bytes(), b'AURORA_SDL_PROXY_V1')
        self.assertFalse(self.original.exists())

    def test_a_mod_that_is_not_known_is_left_alone(self):
        self.run_it()
        other = SDL.read_bytes() + b'\0libSDL3.some-original.so\0'
        self.library.write_bytes(other)  # and it may pass on to Horizon
        for more in ((), ('--uninstall',)):
            self.assertIn('another mod', self.run_it(*more, ok=False))
            self.assertEqual(self.library.read_bytes(), other)
            self.assertEqual(self.original.read_bytes(), SDL.read_bytes())


if __name__ == '__main__':
    unittest.main()
