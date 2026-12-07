#!/usr/bin/env python3
"""Default optimized build/train/install path; --install-only uses verified artifacts."""
import argparse,pathlib,subprocess
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--install-only',action='store_true');a=p.parse_args()
directory=pathlib.Path(__file__).resolve().parent
commands=[] if a.install_only else [['python3',str(directory/'build_pipeline.py'),'generate'],['python3',str(directory/'train_pipeline.py')],['python3',str(directory/'build_pipeline.py'),'use']]
commands.append(['python3',str(directory/'install_optimized.py')])
for command in commands:subprocess.run(command,check=True)
