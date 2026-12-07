#!/usr/bin/env python3
"""Restore the runtime paths saved by install_optimized.py; leave config alone."""
import json,os,pathlib,shutil,sys
backup=pathlib.Path(sys.argv[1]) if len(sys.argv)>1 else pathlib.Path(__file__).resolve().parent
data=json.loads((backup/'rollback.json').read_text())
for entry in data['paths']:
    target=pathlib.Path(entry['path']);temporary=target.with_name(target.name+'.rollback-new')
    if temporary.exists() or temporary.is_symlink():temporary.unlink()
    if entry['kind']=='file':shutil.copy2(backup/entry['saved'],temporary);os.replace(temporary,target)
    elif entry['kind']=='symlink':temporary.symlink_to(entry['link']);os.replace(temporary,target)
    elif target.exists() or target.is_symlink():target.unlink()
print('Restored previous BSDR runtime and launcher. User configuration was left unchanged.')
