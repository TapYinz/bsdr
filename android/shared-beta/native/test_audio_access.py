#!/usr/bin/env python3
"""Audio access policy/transaction tests; never modifies host permissions."""
import importlib.util,os,pathlib,stat,tempfile,unittest
from unittest.mock import patch
spec=importlib.util.spec_from_file_location('audio_access',pathlib.Path(__file__).with_name('audio_access.py'))
a=importlib.util.module_from_spec(spec);spec.loader.exec_module(a)
class Access(unittest.TestCase):
 def setUp(self):
  self.tmp=tempfile.TemporaryDirectory();self.addCleanup(self.tmp.cleanup)
  self.root=pathlib.Path(self.tmp.name);self.rules=self.root/'rules';self.rules.mkdir()
  self.card=self.root/'card0';self.card.mkdir();self.node=self.root/'controlC0';self.node.touch()
  self.calls=[];self.fail=False;self.denied=True;self.seatInactive=True;self.managed=False
  def run(args):
   self.calls.append(args)
   if args[0]=='getfacl':return 'user::rw-\nuser:alice:rw-\ngroup::rw-\nother::---\n'
   if args[:2]==['udevadm','control'] and self.fail:self.fail=False;raise RuntimeError('reload failed')
   return ''
  p=patch.object(a.shutil,'which',side_effect=lambda name:'/usr/bin/'+name);p.start();self.addCleanup(p.stop)
  p=patch.object(a.subprocess,'run',side_effect=lambda args,**kw:self.calls.append(args));p.start();self.addCleanup(p.stop)
  for target,value in [('RULES',self.rules),('BACKUPS',self.root/'backups')]:
   p=patch.object(a,target,value);p.start();self.addCleanup(p.stop)
  for name,value in [('cards',lambda:[('TestCard',self.card)]),('devices',lambda p:[self.node]),('tags',lambda p:[] if list(self.rules.glob('*.rules')) else ['uaccess']),('inactive',lambda uid:self.seatInactive),('run',run)]:
   p=patch.object(a,name,value);p.start();self.addCleanup(p.stop)
  for obj,name,value in [(a.pwd,'getpwuid',lambda uid:type('User',(),{'pw_name':'alice'})()),(a.os,'getuid',lambda:1001),(a.os,'geteuid',lambda:0),(a.os,'access',lambda p,m:not self.denied),(a.stat,'S_ISCHR',lambda mode:True)]:
   p=patch.object(obj,name,value);p.start();self.addCleanup(p.stop)
  p=patch.dict(os.environ,{'SUDO_UID':'1001'});p.start();self.addCleanup(p.stop)
 def test_offer_only_confirmed_denial_inactive_uaccess(self):
  self.assertEqual(a.probe(1001)[:2],('configure','TestCard'))
  self.denied=False;self.assertIsNone(a.probe(1001))
  self.denied=True;self.seatInactive=False;self.assertIsNone(a.probe(1001))
  self.denied=False;self.assertEqual(a.probe(1001,["TestCard"])[0],"configure")
  with patch.object(a,'tags',return_value=[]):self.assertIsNone(a.probe(1001))
 def test_configure_and_undo(self):
  self.assertIn('configured',a.apply('configure','TestCard',1001))
  target=a.rule_path('TestCard',1001)
  self.assertEqual(target.read_text(),a.rule_for('TestCard','alice'))
  self.assertEqual(a.probe(1001)[0],'undo')
  self.assertIn('restored',a.apply('undo','TestCard',1001));self.assertFalse(target.exists())
  self.assertTrue(any(c[:2]==['setfacl','-x'] for c in self.calls))
 def test_no_foreign_rule_overwrite(self):
  target=a.rule_path('TestCard',1001);target.write_text('foreign policy')
  with self.assertRaisesRegex(RuntimeError,'unrecognized'):a.apply('configure','TestCard',1001)
  self.assertEqual(target.read_text(),'foreign policy')
 def test_failed_transaction_rolls_back(self):
  self.fail=True
  with self.assertRaises(RuntimeError):a.apply('configure','TestCard',1001)
  self.assertFalse(a.rule_path('TestCard',1001).exists())
  self.assertTrue(any(c[0]=='setfacl' and c[1].startswith('--restore=') for c in self.calls))
 def test_failed_undo_restores_rule(self):
  a.apply('configure','TestCard',1001)
  target=a.rule_path('TestCard',1001);original=target.read_text()
  self.fail=True
  with self.assertRaises(RuntimeError):a.apply('undo','TestCard',1001)
  self.assertEqual(target.read_text(),original)
 def test_interruption_rolls_back(self):
  original=a.run
  def interrupt(args):
   if args[:2]==['udevadm','control']:a.interrupted(15,None)
   return original(args)
  with patch.object(a,'run',side_effect=interrupt):
   with self.assertRaisesRegex(RuntimeError,'interrupted'):a.apply('configure','TestCard',1001)
  self.assertFalse(a.rule_path('TestCard',1001).exists())
 def test_missing_tools_and_unknown_undo_make_no_change(self):
  with patch.object(a.shutil,'which',return_value=None):
   with self.assertRaises(RuntimeError):a.apply('configure','TestCard',1001)
  with self.assertRaises(RuntimeError):a.apply('undo','TestCard',1001)
  self.assertFalse(list(self.rules.glob('*.rules')))
 def test_authenticated_user_only_and_safe_identifiers(self):
  with self.assertRaises(RuntimeError):a.apply('configure','TestCard',1002)
  with self.assertRaises(RuntimeError):a.apply('configure','../bad',1001)
  with patch.object(a.os,'geteuid',return_value=1001):
   with self.assertRaises(RuntimeError):a.apply('configure','TestCard',1001)
 def test_ambiguous_or_absent_card(self):
  with patch.object(a,'cards',return_value=[('TestCard',self.card)]*2):
   self.assertIsNone(a.probe(1001))
   with self.assertRaises(RuntimeError):a.apply('configure','TestCard',1001)
 def test_legacy_rule_exact_match_only(self):
  legacy=self.rules/'72-oneplus6t-audio-access.rules'
  legacy.write_text('# previous verified rule\n'+a.rule_for('O6T','tapyinz').splitlines()[-1]+'\n')
  self.assertEqual(a.owned_rule('O6T',1000,'tapyinz'),legacy)
  legacy.write_text('other policy');self.assertIsNone(a.owned_rule('O6T',1000,'tapyinz'))
if __name__=='__main__':unittest.main()
