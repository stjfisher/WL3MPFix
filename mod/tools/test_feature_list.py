import contextlib, io, pathlib, sys, tempfile, unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import feature_list

def left_out(names, rules, build):
    return sorted(set(names) - set(feature_list.kept(names, rules, build)))


class FeatureListTests(unittest.TestCase):
    def test_source_release_has_nothing_to_leave_out(self):
        # The source release ships without the auto-update, log-upload, debug and harness sources, so its
        # public_exclude.txt has no rules and a public build compiles every feature source.
        rules = feature_list.parse_rules((feature_list.MOD / 'public_exclude.txt').read_text(encoding='utf-8'))
        names = sorted(p.name for p in (feature_list.MOD / 'src' / 'features').glob('*.c'))
        self.assertEqual(rules, [])
        self.assertEqual(left_out(names, rules, 'public'), [])
        for prefix in ('autoupdate', 'logstream', 'debug_'):
            self.assertEqual([n for n in names if n.startswith(prefix)], [])
        self.assertEqual([n for n in names if n.endswith('_debugcmd.c')], [])

    def test_keep_overrides_a_matching_glob_wherever_it_stands(self):
        names = ['drop_diagnostics.c', 'lobby_diagnostics.c', 'ammo_fix.c']
        for rules in ([('public', '*_diagnostics.c'), ('keep', 'drop_diagnostics.c')],
                      [('keep', 'drop_diagnostics.c'), ('public', '*_diagnostics.c')]):
            self.assertEqual(left_out(names, rules, 'public'), ['lobby_diagnostics.c'])

    def test_patterned_keep(self):
        names = ['drop_diagnostics.c', 'drop_diagnostics_logic.c', 'lobby_diagnostics.c']
        rules = [('public', '*diagnostics*.c'), ('keep', 'drop_*.c')]
        self.assertEqual(left_out(names, rules, 'public'), ['lobby_diagnostics.c'])

    def test_public_scope_stays_in_the_twin(self):
        names = ['debug_harness.c', 'logstream.c', 'ammo_fix.c']
        rules = [('public', 'debug_*.c'), ('both', 'logstream*.c')]
        self.assertEqual(left_out(names, rules, 'public'), ['debug_harness.c', 'logstream.c'])
        self.assertEqual(left_out(names, rules, 'twin'), ['logstream.c'])

    def test_a_rule_matching_no_file_is_reported(self):
        names = ['ammo_fix.c', 'debug_probe.c']
        rules = [('public', 'debug_*.c'), ('both', 'autoupdate*.c'), ('keep', 'drop_diagnostics.c')]
        self.assertEqual(feature_list.unmatched(names, rules), [('both', 'autoupdate*.c'), ('keep', 'drop_diagnostics.c')])

    def test_malformed_lines_raise(self):
        for text in ('public', 'public debug_*.c extra', 'drop debug_*.c'):
            with self.assertRaises(ValueError):
                feature_list.parse_rules(text)
        self.assertEqual(feature_list.parse_rules('# comment\n\n  both  a*.c  \n'), [('both', 'a*.c')])

    def test_main_fails_on_a_stale_rule_and_writes_no_response_file(self):
        root = pathlib.Path(tempfile.mkdtemp(prefix='feature_list_test.'))
        mod, features, rsp = root / 'mod', root / 'mod' / 'src' / 'features', root / 'features.rsp'
        rules, source = mod / 'public_exclude.txt', features / 'ammo_fix.c'
        try:
            features.mkdir(parents=True)
            source.write_text('', encoding='ascii')
            rules.write_text('both ammo_*.c\npublic debug_*.c\n', encoding='ascii')
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                code = feature_list.main(['feature_list.py', 'public', str(rsp)], mod=mod)
            self.assertEqual(code, 1)
            self.assertIn('rule "public debug_*.c" matches no file', out.getvalue())
            self.assertFalse(rsp.exists())
        finally:
            for f in (rsp, source, rules):
                if f.exists():
                    f.unlink()
            for folder in (features, mod / 'src', mod, root):
                if folder.exists():
                    folder.rmdir()


if __name__ == '__main__':
    unittest.main()
