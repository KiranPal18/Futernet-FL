"""Control-plane tests use temporary Python jobs only; never invoke ns-3."""
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import threading
import time
import unittest

SCRIPTS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(SCRIPTS))
from campaign_engine import (CampaignCancelled, CampaignError, campaign_lock,
                             check_legacy_runner, execute_plan, prepare_outputs, write_json)


DUMMY_JOB = """import os
from pathlib import Path
import sys
import time
output, shared, mode = Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3]
(output / 'pid').write_text(str(os.getpid()))
if mode in ('barrier', 'fail'):
    (shared / output.parent.name).touch()
    deadline = time.monotonic() + 8
    while len(list(shared.iterdir())) < 2:
        if time.monotonic() > deadline:
            raise SystemExit('Other worker never started')
        time.sleep(.01)
if mode == 'fail':
    raise SystemExit(7)
if mode == 'wait':
    (shared / output.parent.name).touch()
    time.sleep(60)
(output / 'rounds.csv').write_text('round,value\\n1,42\\n')
"""


class CampaignEngineTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.output = self.root / 'campaign'
        self.shared = self.root / 'ready'; self.shared.mkdir()

    def item(self, name, mode='barrier'):
        output = self.output / name / 'run-001'
        return dict(case=name, run=1, signature=f'settings-{name}', output=str(output),
                    options=dict(numRounds=1), command=[sys.executable, '-c', DUMMY_JOB,
                        str(output), str(self.shared), mode])

    def partial(self, item):
        path = Path(item['output']); path.mkdir(parents=True)
        write_json(path / 'experiment.json', item)
        (path / 'rounds.csv').write_bytes(b'original partial bytes\n')
        return path

    def wait_for(self, path, timeout=8):
        deadline = time.monotonic() + timeout
        while not path.exists():
            if time.monotonic() > deadline:
                self.fail(f'Worker did not create {path}')
            time.sleep(.01)

    def assert_reaped(self, item):
        pid = int((Path(item['output']) / 'pid').read_text())
        with self.assertRaises(ProcessLookupError):
            os.kill(pid, 0)

    def test_two_jobs_must_overlap_and_completed_runs_are_preserved(self):
        plan = [self.item('a'), self.item('b')]
        execute_plan(plan, self.root, workers=2, interval=1)
        originals = {}
        for item in plan:
            path = Path(item['output'])
            self.assertEqual(json.loads((path / 'DONE.json').read_text())['returncode'], 0)
            originals[path] = {p.name: (p.read_bytes(), p.stat().st_mtime_ns) for p in path.iterdir()}
            self.assert_reaped(item)
        prepare_outputs(plan, self.output, resume=True)
        self.assertTrue(all(item['skip'] for item in plan))
        execute_plan(plan, self.root, workers=2)
        for path, original in originals.items():
            self.assertEqual(original, {p.name: (p.read_bytes(), p.stat().st_mtime_ns) for p in path.iterdir()})

    def test_retry_archives_partial_bytes_and_avoids_archive_collisions(self):
        item = self.item('a'); path = self.partial(item)
        archive = self.root / 'campaign-interrupted' / 'a' / 'run-001'
        archive.mkdir(parents=True); (archive / 'old').write_text('retain')
        original = {p.name: p.read_bytes() for p in path.iterdir()}
        prepare_outputs([item], self.output, resume=True, retry_incomplete=True)
        self.assertFalse(path.exists())
        archived = archive.with_name('run-001-2')
        self.assertEqual(original, {p.name: p.read_bytes() for p in archived.iterdir()})
        self.assertEqual((archive / 'old').read_text(), 'retain')

    def test_all_settings_are_checked_before_archiving(self):
        first, second = self.item('a'), self.item('b')
        path = self.partial(first)
        other = self.partial(second)
        write_json(other / 'experiment.json', dict(signature='different'))
        with self.assertRaisesRegex(CampaignError, 'different settings'):
            prepare_outputs([first, second], self.output, resume=True, retry_incomplete=True)
        self.assertTrue(path.exists())
        self.assertFalse((self.root / 'campaign-interrupted').exists())

    def test_resume_never_silently_overwrites_partial_or_completed_data(self):
        item = self.item('a'); path = self.partial(item)
        with self.assertRaisesRegex(CampaignError, 'Interrupted output'):
            prepare_outputs([item], self.output, resume=True)
        write_json(path / 'DONE.json', dict(signature=item['signature'], returncode=0))
        with self.assertRaisesRegex(CampaignError, 'Completed output already exists'):
            prepare_outputs([item], self.output)
        with self.assertRaisesRegex(CampaignError, 'requires --resume'):
            prepare_outputs([item], self.output, retry_incomplete=True)

    def test_campaign_lock_excludes_another_controller(self):
        with campaign_lock(self.output):
            with self.assertRaisesRegex(CampaignError, 'campaign lock'):
                with campaign_lock(self.output):
                    self.fail('Second controller acquired lock')
        with campaign_lock(self.output):
            pass

    def test_legacy_runner_is_detected_before_partial_recovery(self):
        proc = self.root / 'proc' / '123456789'; proc.mkdir(parents=True)
        (proc / 'cwd').symlink_to(self.root, target_is_directory=True)
        (proc / 'cmdline').write_bytes(b'python3.12\0/x/run_experiments.py\0--output-root\0campaign\0')
        with self.assertRaisesRegex(CampaignError, 'already uses'):
            check_legacy_runner(self.output, proc.parent)
        check_legacy_runner(self.root / 'different', proc.parent)

    def test_cancellation_reaps_owned_worker_and_leaves_no_completion_marker(self):
        item = self.item('a', 'wait'); stop = threading.Event(); errors = []
        def run():
            try:
                execute_plan([item], self.root, workers=1, interval=1, stop=stop)
            except BaseException as error:
                errors.append(error)
        thread = threading.Thread(target=run); thread.start()
        try:
            self.wait_for(Path(item['output']) / 'pid')
        finally:
            stop.set(); thread.join(timeout=8)
        self.assertFalse(thread.is_alive())
        self.assertEqual(len(errors), 1)
        self.assertIsInstance(errors[0], CampaignCancelled)
        self.assertFalse((Path(item['output']) / 'DONE.json').exists())
        self.assert_reaped(item)

    def test_failed_worker_stops_other_worker_and_does_not_start_queued_run(self):
        plan = [self.item('a', 'fail'), self.item('b', 'wait'), self.item('c')]
        with self.assertRaisesRegex(CampaignError, 'Simulation failed'):
            execute_plan(plan, self.root, workers=2, interval=1)
        self.assertFalse(Path(plan[2]['output']).exists())
        for item in plan[:2]:
            self.assert_reaped(item)
            self.assertFalse((Path(item['output']) / 'DONE.json').exists())

    def test_supervisor_ctrl_c_waits_for_worker_cleanup(self):
        item = self.item('a', 'wait')
        controller = self.root / 'controller.py'
        controller.write_text('import sys\nsys.path.insert(0, ' + repr(str(SCRIPTS)) + ')\n'
            'from campaign_engine import execute_plan, CampaignCancelled\n'
            'from pathlib import Path\n'
            'try:\n    execute_plan(' + repr([item]) + ', Path(' + repr(str(self.root)) + '), interval=1)\n'
            'except CampaignCancelled:\n    raise SystemExit(130)\n')
        supervisor = ('import sys\nsys.path.insert(0, ' + repr(str(SCRIPTS)) + ')\n'
            'from run_project import run_stage\n'
            'try:\n    run_stage(' + repr([sys.executable, str(controller)]) + ', ' + repr(str(self.root)) + ')\n'
            'except KeyboardInterrupt:\n    raise SystemExit(130)\n')
        with (self.root / 'supervisor.log').open('w') as log:
            process = subprocess.Popen([sys.executable, '-c', supervisor], stdout=log,
                                       stderr=subprocess.STDOUT, start_new_session=True)
            try:
                self.wait_for(Path(item['output']) / 'pid')
                process.send_signal(signal.SIGINT)
                self.assertEqual(process.wait(timeout=10), 130)
            finally:
                if process.poll() is None:
                    process.kill(); process.wait()
        self.assert_reaped(item)
        self.assertFalse((Path(item['output']) / 'DONE.json').exists())


if __name__ == '__main__':
    unittest.main()
