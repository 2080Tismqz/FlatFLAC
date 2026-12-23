"""Tiny deterministic packet tables for capped SNR recovery."""
import unittest
import numpy as np
from src.v11_engine import _recover_capped_snr


class RecoveryTests(unittest.TestCase):
    def solve(self, goal, capped=True, limit=30):
        # One frame may be lossless. The baseline protects the quieter frame.
        opts = np.array([[0, 0], [2, 2], [4, 4]])
        mask = opts != 4
        rates = np.array([[20, 20], [10, 10], [0, 0]])
        signal = np.broadcast_to([[.1], [.12]], (2, 4))
        error = np.zeros((3, 2, 4))
        error[1, 0] = 1e-6
        error[1, 1] = 1.09e-6
        prior = dict(capped=capped, hit_goal=False, choice=np.array([0, 1]), total_bytes=37)
        return _recover_capped_snr(opts, mask, rates, error, signal, signal.sum(),
                                   7, goal, limit + 7, prior)

    def test_fit_without_extra_bytes(self):
        k, info = self.solve(53.3)
        self.assertEqual(k.tolist(), [2, 0])
        self.assertEqual(info['total_bytes'], 37)
        self.assertGreaterEqual(info['snr_db'], 53.3)
        self.assertFalse(info['capped'])

    def test_fallback(self):
        self.assertIsNone(self.solve(65))
        self.assertIsNone(self.solve(53.3, limit=19))
        self.assertIsNone(self.solve(53.3, capped=False))
