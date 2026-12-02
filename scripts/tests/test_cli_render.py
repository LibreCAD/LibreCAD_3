"""Check the real-GL TGA regression's output gate with synthetic bytes."""
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from verify_cli_render import require_geometry, validate_tga


class CliRenderValidationTests(unittest.TestCase):
    def test_rejects_blank_truncated_or_mislabelled_output(self):
        with tempfile.TemporaryDirectory() as tmp:
            path=Path(tmp)/'out.tga';header=bytearray(18);header[2]=2;header[12]=5;header[14]=3;header[16]=24
            pixels=bytes([1,2,3,4,5,6]*7+[7,8,9]);valid=bytes(header)+pixels
            path.write_bytes(valid);self.assertEqual(2+1,validate_tga(path,5,3)['unique_rgb'])
            variants=[bytes(header)+bytes(45),valid[:-1],valid+b'\0',b'PNG'+valid[3:]]
            for data in variants:
                with self.subTest(size=len(data)):
                    path.write_bytes(data)
                    with self.assertRaises(ValueError):validate_tga(path,5,3)

    def test_rejects_background_only_as_geometry(self):
        with tempfile.TemporaryDirectory() as tmp:
            rendered=Path(tmp)/'fixture.tga'
            gradient=bytes([value for value in range(145) for _ in range(3)])
            rendered.write_bytes(bytes(18)+gradient)
            with self.assertRaises(ValueError):require_geometry(rendered)
            rendered.write_bytes(bytes(18)+gradient+bytes([255,255,255]))
            require_geometry(rendered)


if __name__=='__main__':unittest.main()
