import gzip
import os
import subprocess
import tempfile
import unittest
from pathlib import Path

from web_dist import stage
from player import link_player, version


class DeploymentTest(unittest.TestCase):
    def test_player_release(self):
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp)
            script = src / 'vengi-scenegame.js'
            binary = src / 'vengi-scenegame.wasm'
            script.write_bytes(b'js')
            binary.write_bytes(b'wasm')
            first = version(src)
            html = '<script src=vengi-scenegame.js async></script>'
            linked = link_player(html, first)
            self.assertIn(f'/player/{first}/vengi-scenegame.js', linked)
            self.assertEqual(link_player(linked, first), linked)
            binary.write_bytes(b'new')
            second = version(src)
            self.assertNotEqual(first, second)
            self.assertNotIn(first, link_player(linked, second))
            script.write_bytes(b'updated')
            self.assertNotEqual(second, version(src))
            with self.assertRaises(ValueError):
                link_player('<html></html>', first)

    def test_compressed_assets(self):
        with tempfile.TemporaryDirectory() as tmp:
            src, dst = Path(tmp) / 'site', Path(tmp) / 'deployment'
            (src / 'play').mkdir(parents=True)
            (src / 'play/scene-assets').mkdir()
            compressed = ['play/map.vengi', 'activity.js', 'play/runtime.wasm',
                          'play/scene-assets/123-font.ttf', 'play/scene-assets/456-de_DE.po']
            files = compressed + ['index.html', 'preview.webp', 'font.ttf', 'de_DE.po']
            for name in files:
                (src / name).write_bytes(name.encode())
            stage(src, dst)
            for name in compressed:
                data = (dst / (name + '.gz')).read_bytes()
                self.assertEqual(data[8], 2)  # gzip maximum compression
                self.assertEqual(gzip.decompress(data), (src / name).read_bytes())
                self.assertFalse((dst / name).exists())
            for name in files[len(compressed):]:
                self.assertEqual((dst / name).read_bytes(), name.encode())
            with self.assertRaises(ValueError):
                stage(src, src / 'play')

    def test_sftp_batch(self):
        root = Path(__file__).resolve().parents[2]
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)
            player = path / 'player'
            player.mkdir()
            for name in ('vengi-scenegame.wasm', 'vengi-scenegame.js', 'coi-serviceworker.js',
                         'font.ttf'):
                (player / name).write_text(name)
            (player / 'vengi-scenegame.html').write_text('<script src="vengi-scenegame.js"></script>')
            (path / 'scene.vengi').write_text('scene')
            sftp = path / 'sftp'
            sftp.write_text('#!/bin/sh\nset -eu\ncat "$2" >batch\ngzip -t "$(dirname "$2")"/*.gz\n')
            sftp.chmod(0o700)
            args = ['make', '-f', str(root / 'contrib/scenegame.mk'), 'GAME=demo',
                    f'VENGI_DIR={root}', 'SCENE=scene.vengi', 'SCENEGAME_WEB=player',
                    'DEPLOY_DIR=/demo', 'DEPLOY_HOST=test.invalid']
            for target, shared, count in [('deploy', '', 1), ('deploy-web', '', 4), ('deploy-web', '/site', 7)]:
                subprocess.run(args + [target, f'DEPLOY_ROOT={shared}'], cwd=path, check=True, stdout=subprocess.DEVNULL,
                               env=dict(os.environ, PATH=tmp + os.pathsep + os.environ['PATH']))
                batch = (path / 'batch').read_text()
                self.assertEqual(sum(line.startswith('rename ') and line.endswith('.gz"')
                                     for line in batch.splitlines()), count)
                self.assertEqual(batch.count('ln -s '), 4 if shared else 0)
                self.assertEqual('/site/player/' in batch, bool(shared))
                self.assertIn('"demo.vengi.gz"', batch)
                self.assertNotRegex(batch, r'\.(?:vengi|wasm|js)"')
            (player / 'scene-assets').mkdir()
            for asset in ('123-font.ttf', '456-de_DE.po'):
                (player / 'scene-assets' / asset).write_bytes(b'data')
            subprocess.run(args + ['deploy-web', 'DEPLOY_ROOT=/site'], cwd=path, check=True,
                           stdout=subprocess.DEVNULL, env=dict(os.environ, PATH=tmp + os.pathsep + os.environ['PATH']))
            batch = (path / 'batch').read_text()
            self.assertIn('-mkdir scene-assets', batch)
            self.assertIn('"scene-assets/123-font.ttf.gz"', batch)
            self.assertIn('"scene-assets/456-de_DE.po.gz"', batch)


if __name__ == '__main__':
    unittest.main()
