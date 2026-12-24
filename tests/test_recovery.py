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

class GapTests(unittest.TestCase):
    def test_thresholds(self):
        from src.v11_engine import _gap_rows
        cap = np.full(100, 12)
        opts = np.array([cap*0, cap, cap+2])
        def probe(count, bits=16, mono=False):
            return _gap_rows(opts, np.where(np.arange(100)<count,12,14), cap, bits, mono)
        self.assertIsNone(probe(2))
        self.assertEqual(probe(3)[:,0].tolist(), [2,3])
        self.assertEqual(probe(8,24,True)[:,0].tolist(), [8,10,12,14])
        cap[-1] = 0
        self.assertTrue(np.all(probe(9)[:,-1] == 0))

    def test_floor(self):
        from src.v11_engine import _gap_rows
        for b,k in [(16,2),(24,8)]:
            self.assertIsNone(_gap_rows(np.array([[0],[k]]),np.array([k]),np.array([10]),b,False))

    def test_auto_prefers_vulkan_for_all_lengths(self):
        from unittest.mock import patch
        from src import v11_engine as eng
        with patch.object(eng, 'VulkanRdBackend') as vk:
            for seconds, batch in [(1, False), (60, False), (1, True)]:
                self.assertIs(eng.create_backend(duration_s=seconds, batch=batch), vk.return_value)
        with patch.object(eng, 'VulkanRdBackend', side_effect=RuntimeError), patch.object(eng, 'CpuRdBackend') as cpu:
            self.assertIs(eng.create_backend(), cpu.return_value)

    def test_retry_and_refinement_defaults(self):
        from inspect import signature
        from src.v11_engine import encode_v11
        for k in ('gap_retry', 'gpu_refine'):
            self.assertIs(signature(encode_v11).parameters[k].default, True)
