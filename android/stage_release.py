"""Prepare a private COPY of the pinned decoder for Android builds."""
from pathlib import Path
import sys,hashlib,shutil,subprocess
root=Path(__file__).resolve().parent
base=Path(sys.argv[1]).resolve()
original=base/'sources/dsd-neo'
stage=base/'release-dsd'
if stage.exists():
    raise SystemExit(f'Use a fresh workspace, {stage} exists')
shutil.copytree(original,stage,symlinks=False)
for target,name,digest in [
 ('src/protocol/edacs/edacs-bch3.c','edacs.c','b270e97d931542a5a7724b905730c0cc23c363b4ac3784cc69bcf0ee947fab59'),
 ('include/dsd-neo/fec/Golay24.hpp','Golay24.hpp','38c83846877fe2404ab1902573f7ee0c01d7b1df5e7ecb8e0633166386daea6e')]:
    if hashlib.sha256((stage/target).read_bytes()).hexdigest()!=digest:
        raise SystemExit('Unexpected source revision for '+target)
    shutil.copyfile(root/'fec'/name,stage/target)
subprocess.run([sys.executable,root/'patch_decoder.py','--source',stage],check=True)
subprocess.run([sys.executable,root/'patch_iq.py',stage],check=True)

# Apply only to the verified, private Android copy after IQ and FEC changes.
subprocess.run(['patch','--batch','--forward','--fuzz=0','-p1','-i',root/'without-tetra.patch'],cwd=stage,check=True)
