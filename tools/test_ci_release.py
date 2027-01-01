# SPDX-License-Identifier: GPL-3.0-or-later
import importlib.util, json, subprocess, sys, types, unittest
from pathlib import Path
from unittest.mock import patch
sys.modules['ci_package_audit']=types.SimpleNamespace(PLATFORMS=(),audit=None)
spec=importlib.util.spec_from_file_location('ci_release',Path(__file__).with_name('ci_release.py'))
m=importlib.util.module_from_spec(spec); spec.loader.exec_module(m)
NAME='build-info-macos-arm64.json'; TAG='v1.0.0'
def state(present=True,draft=True,body='<!-- openrac-ci-commit: abc -->'):
    return {'isDraft':draft,'body':body,'assets':[{'name':NAME}] if present else []}
def result(code=0,stderr=''):
    return subprocess.CompletedProcess(['gh'],code,stdout='',stderr=stderr)
class CleanupTests(unittest.TestCase):
    def test_error_after_successful_delete_is_recovered(self):
        states=iter([state(),state(False)]); calls=[]
        def gh(*args,**kwargs): calls.append(args); return result(1,'transport failed')
        with patch.object(m,'commit',return_value='abc'),patch.object(m,'release',side_effect=lambda tag:next(states)),patch.object(m,'gh',side_effect=gh): m.delete_receipt(TAG,NAME)
        self.assertEqual(len(calls),1)
    def test_still_present_retries_three_then_reports_stderr(self):
        calls=[]
        def gh(*args,**kwargs): calls.append(args); return result(1,'permission denied')
        with patch.object(m,'commit',return_value='abc'),patch.object(m,'release',return_value=state()),patch.object(m,'gh',side_effect=gh):
            with self.assertRaisesRegex(RuntimeError,'after 3 attempts; asset remains.*permission denied'): m.delete_receipt(TAG,NAME)
        self.assertEqual(len(calls),3)
    def test_published_release_refuses_delete(self):
        with patch.object(m,'commit',return_value='abc'),patch.object(m,'release',return_value=state(draft=False)),patch.object(m,'gh') as gh:
            with self.assertRaises(AssertionError): m.delete_receipt(TAG,NAME)
            gh.assert_not_called()
    def test_changed_marker_refuses_delete(self):
        with patch.object(m,'commit',return_value='abc'),patch.object(m,'release',return_value=state(body='other')),patch.object(m,'gh') as gh:
            with self.assertRaises(AssertionError): m.delete_receipt(TAG,NAME)
            gh.assert_not_called()
    def test_gh_failure_surfaces_stderr(self):
        with patch.object(m.subprocess,'run',return_value=result(1,'useful failure')):
            with self.assertRaisesRegex(RuntimeError,'useful failure'): m.gh('release','upload',TAG)
if __name__=='__main__': unittest.main(verbosity=2)
