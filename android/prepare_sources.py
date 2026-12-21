#!/usr/bin/env python3
"""Stage equivalent C++17 spelling for the ARM64 Android kit's libc++ 11.
The canonical Linux sources remain unchanged. No DSP or UI semantics are changed.
"""
import pathlib,shutil,re,os
root=pathlib.Path(__file__).resolve().parent
output=pathlib.Path(os.getenv('BSDR_WORKSPACE',root.parents[1]))/'ported-beta'
source=root/'shared-beta' if (root/'shared-beta').is_dir() else root.parent/'beta'
shutil.copytree(source,output,dirs_exist_ok=True,ignore=shutil.ignore_patterns('bsdr','__pycache__'))
compat='''#pragma once
#include <string>
inline constexpr double bsdr_pi=3.141592653589793238462643383279502884;
template<class C,class K> bool bsdr_contains(const C& c,const K& k){return c.find(k)!=c.end();}
inline bool bsdr_starts_with(const std::string& s,const std::string& p){return s.size()>=p.size()&&s.compare(0,p.size(),p)==0;}
inline bool bsdr_ends_with(const std::string& s,const std::string& p){return s.size()>=p.size()&&s.compare(s.size()-p.size(),p.size(),p)==0;}
'''
(output/'android_compat.hpp').write_text(compat)
pattern=re.compile(r'\b([A-Za-z_]\w*(?:(?:\.|->)[A-Za-z_]\w*)*)\.(contains|starts_with|ends_with)\(')
for p in output.rglob('*'):
 if p.suffix not in ('.cpp','.hpp'):continue
 text=p.read_text();changed=False
 if '#include <numbers>' in text:text=text.replace('#include <numbers>','');changed=True
 if 'std::numbers::pi' in text:text=text.replace('std::numbers::pi','bsdr_pi');changed=True
 while True:
  match=pattern.search(text)
  if not match:break
  start=match.end();index=start;depth=1;quote=None;escaped=False
  while index<len(text) and depth:
   c=text[index]
   if quote:
    if escaped:escaped=False
    elif c=='\\':escaped=True
    elif c==quote:quote=None
   elif c in ('"',"'"):quote=c
   elif c=='(':depth+=1
   elif c==')':depth-=1
   index+=1
  assert depth==0,(p,match.group())
  arg=text[start:index-1];replacement='bsdr_'+match.group(2)+'('+match.group(1)+','+arg+')'
  text=text[:match.start()]+replacement+text[index:];changed=True
 if changed:
  relative=p.relative_to(output);include='../'*len(relative.parts[:-1])+'android_compat.hpp'
  text='#include "'+include+'"\n'+text
 p.write_text(text)
print('Prepared C++17-compatible BSDR source at',output)
