"""Small regression checks on the frozen scoring contract."""
import copy
import unittest

from report import ARCHIVE, RESULTS, load
from score import TRAIN, VALIDATION, case_score, panel_from_cases


class ContractTest(unittest.TestCase):
    def setUp(self):
        controls = load(RESULTS / 'controls.json')
        self.refs = {}
        self.values = {}
        self.cases = {}
        for a in TRAIN + VALIDATION:
            self.refs[a] = {'Config3': load(ARCHIVE / 'Config3' / a / 'receipt.json')['metrics'],
                            **controls.get(a, {})}
            r = load(ARCHIVE / 'R12' / a / 'receipt.json')
            self.values[a] = r['metrics']
            self.cases[a] = case_score(a, r['metrics'], self.refs[a], 8)
            self.cases[a]['binary_sha256'] = r['binary_sha256']

    def panel(self, role='controller'):
        return panel_from_cases(self.cases, self.refs.__getitem__, role=role, suite='submission')

    def test_panel_guard_is_separate(self):
        self.assertTrue(all(x['eligible'] for x in self.cases.values()))
        result = self.panel()
        self.assertFalse(result['can_promote'])
        self.assertEqual(result['issues'], ['validation.regressed.mean_scaled_tns.setup'])

    def test_hold_closure_and_drc(self):
        v = copy.copy(self.values['T05'])
        v.update(hold_wns_ps=-0.1, drc=1)
        issues = case_score('T05', v, self.refs['T05'], 8)['issues']
        self.assertIn('hold_lost_closure', issues)
        self.assertIn('route_not_clean', issues)

    def test_mixed_binaries_and_missing_case(self):
        self.cases['T05']['binary_sha256'] = 'other'
        self.assertIn('mixed_binary_or_resource_class', self.panel()['issues'])
        del self.cases['V05']
        with self.assertRaises(ValueError):
            self.panel()

    def test_writer_cannot_score_submission(self):
        with self.assertRaises(ValueError):
            self.panel('writer')

    def test_denominator_uses_primary(self):
        v = self.cases['V05']['pairs']['Config3']['setup']
        b = self.refs['V05']['Config3']
        self.assertEqual(v['tns_denominator_ns'], b['period_ns'] + abs(b['setup_tns_ns']))


if __name__ == '__main__':
    unittest.main()
