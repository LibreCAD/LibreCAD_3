#!/usr/bin/env python3
"""Opt-in real-GL CLI/TGA regression; source CI does not imply GPU acceptance."""
import argparse
import hashlib
import json
import os
import tempfile
from pathlib import Path

from renderer_process import run_command


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def validate_tga(path, width, height):
    if path.is_symlink() or not path.is_file() or path.stat().st_size!=18+width*height*3:
        raise ValueError('Invalid TGA file or size')
    data=path.read_bytes()
    header=bytearray(18);header[2]=2
    header[12:14]=width.to_bytes(2,'little');header[14:16]=height.to_bytes(2,'little');header[16]=24
    if len(data)!=18+width*height*3 or data[:18]!=bytes(header):
        raise ValueError('Invalid TGA header, size or pixel layout')
    pixels=data[18:];unique=len({pixels[i:i+3] for i in range(0,len(pixels),3)})
    if not any(pixels) or (width>3 and unique<2):
        raise ValueError('CLI rendered a blank image')
    return dict(sha256=hashlib.sha256(data).hexdigest(),unique_rgb=unique,bytes=len(data))


def require_geometry(rendered):
    # This fixture draws white entities over a gradient bounded by RGB 0x90.
    # A brighter pixel is evidence of document rendering, not the background.
    pixels=rendered.read_bytes()[18:]
    if not any(min(pixels[i:i+3])>0x90 for i in range(0,len(pixels),3)):
        raise ValueError('Fixture contains no pixels brighter than the background')


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--app',type=Path,required=True)
    parser.add_argument('--report-dir',type=Path,required=True)
    parser.add_argument('--timeout',type=int,default=60)
    args=parser.parse_args()
    if not 0<args.timeout<=300:parser.error('timeout must be between 1 and 300 seconds')
    app=args.app.resolve(strict=True);fixture=(Path(__file__).resolve().parent.parent/'luacmdinterface/test.lua').resolve(strict=True)
    args.report_dir.mkdir(parents=True,exist_ok=True)
    directory=Path(tempfile.mkdtemp(prefix='cli-render-',dir=args.report_dir)).resolve()
    script=Path(__file__).resolve();process_helper=script.with_name('renderer_process.py')
    app_hash,fixture_hash=digest(app),digest(fixture)
    script_hash,process_hash=digest(script),digest(process_helper)
    cases=(('default',[], 'out.tga',3,2),('extensionless',['-o','noext'],'noext',101,80),
           ('uppercase',['-o','output.TGA'],'output.TGA',101,80),
           ('explicit',['-o','output.png','-t','tGa'],'output.png',101,80))
    env={k:v for k,v in os.environ.items() if not k.startswith(('LD_','DYLD_'))}
    records=[];original=Path.cwd()
    try:
        for name,extra,filename,width,height in cases:
            where=directory/name;where.mkdir()
            command=[str(app),'-i',fixture.as_uri(),'-w',str(width),'-h',str(height),*extra]
            os.chdir(where)
            scope=run_command(command,where,args.timeout,env)
            stdout=(where/'stdout.log').read_bytes();stderr=(where/'stderr.log').read_bytes()
            if b'test.lua: added 504 entities' not in stdout:
                raise ValueError('CLI fixture did not complete')
            if any(text in stdout+stderr for text in (b'Cannot compile Shader',b'Error linking program')):
                raise ValueError('CLI shader compilation or link failed')
            records.append(dict(name=name,process=scope,output=filename,**validate_tga(where/filename,width,height)))
    finally:
        os.chdir(original)
    require_geometry(directory/'extensionless'/'noext')
    if len({record['sha256'] for record in records[1:4]})!=1:
        raise ValueError('Equivalent TGA format selections rendered different bytes')
    if (digest(app)!=app_hash or digest(fixture)!=fixture_hash or
            digest(script)!=script_hash or digest(process_helper)!=process_hash):
        raise ValueError('CLI binary, fixture or test helper changed during execution')
    report=dict(evidence_kind='cli-real-gl-render-regression',phase_or_platform_accepted=False,
                app_sha256=app_hash,fixture_sha256=fixture_hash,script_sha256=script_hash,
                process_helper_sha256=process_hash,cases=records)
    (directory/'report.json').write_text(json.dumps(report,indent=2)+'\n')
    print('CLI real-GL TGA regression: PASS; '+str(directory))


if __name__=='__main__':
    main()
