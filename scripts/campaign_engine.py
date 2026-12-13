"""Bounded independent-run execution, cancellation, locking and safe recovery."""
from concurrent.futures import FIRST_COMPLETED, ThreadPoolExecutor, wait
from contextlib import contextmanager
import fcntl
import json
import os
from pathlib import Path
import shutil
import signal
import subprocess
import threading
import time
from watch_progress import elapsed_text, run_progress


class CampaignError(RuntimeError):
    pass


class CampaignCancelled(CampaignError):
    pass


def write_json(path, value):
    temporary = path.with_name(f".{path.name}.{os.getpid()}.{threading.get_ident()}.tmp")
    temporary.write_text(json.dumps(value, indent=2) + "\n")
    temporary.replace(path)


def check_legacy_runner(output, proc_root=Path("/proc")):
    """Protect the transition from earlier runners that did not acquire a lock."""
    output = Path(output).resolve()
    for process in proc_root.iterdir():
        if not process.name.isdigit() or int(process.name) == os.getpid():
            continue
        try:
            argv = (process / "cmdline").read_bytes().decode(errors="replace").split("\0")
            if not any(Path(arg).name == "run_experiments.py" for arg in argv if arg):
                continue
            value = None
            for index, arg in enumerate(argv):
                if arg == "--output-root" and index + 1 < len(argv):
                    value = argv[index + 1]
                elif arg.startswith("--output-root="):
                    value = arg.split("=", 1)[1]
            candidate = Path(value).expanduser() if value else Path("results/campaign")
            if not candidate.is_absolute():
                candidate = (process / "cwd").resolve() / candidate
            if candidate.resolve() == output:
                raise CampaignError(f"Campaign process {process.name} already uses {output}. "
                                    "Stop it in its terminal before restarting with more workers.")
        except (OSError, ValueError):
            continue


@contextmanager
def campaign_lock(output):
    output.mkdir(parents=True, exist_ok=True)
    with (output / ".campaign.lock").open("a+") as lock:
        try:
            fcntl.flock(lock.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            raise CampaignError(f"Another runner holds the campaign lock in {output}") from None
        try:
            lock.seek(0); lock.truncate(); lock.write(str(os.getpid()) + "\n"); lock.flush()
            yield
        finally:
            fcntl.flock(lock.fileno(), fcntl.LOCK_UN)


def prepare_outputs(plan, output, resume=False, retry_incomplete=False):
    """Validate every destination before archiving any partial output."""
    if retry_incomplete and not resume:
        raise CampaignError("--retry-incomplete requires --resume")
    archives = []
    for item in plan:
        item.pop("skip", None)
        path = Path(item["output"])
        if not path.exists() or not any(path.iterdir()):
            continue
        done = path / "DONE.json"
        record_path = done if done.is_file() else path / "experiment.json"
        try:
            record = json.loads(record_path.read_text())
        except (OSError, ValueError) as error:
            raise CampaignError(f"Cannot verify existing output {path}: {error}") from None
        if not isinstance(record, dict) or record.get("signature") != item["signature"]:
            raise CampaignError(f"Existing output has different settings: {path}; use a fresh --output-root")
        if done.is_file():
            if record.get("returncode") != 0:
                raise CampaignError(f"Invalid completion marker: {done}")
            if not resume:
                raise CampaignError(f"Completed output already exists: {path}. Add --resume to keep it.")
            item["skip"] = True
        elif retry_incomplete:
            archives.append((item, path))
        else:
            raise CampaignError(f"Interrupted output: {path}. Use --resume --retry-incomplete to archive "
                                "partial data outside the campaign and restart that run from round 1.")
    for item, path in archives:
        directory = output.with_name(output.name + "-interrupted") / item["case"]
        directory.mkdir(parents=True, exist_ok=True)
        destination = directory / path.name
        suffix = 2
        while destination.exists():
            destination = directory / f"{path.name}-{suffix}"; suffix += 1
        shutil.move(str(path), str(destination))
        print(f"Preserved incomplete output: {destination}", flush=True)


def _terminate_owned(process):
    """Terminate only the new process group created by this worker."""
    if process.poll() is not None:
        return
    try:
        os.killpg(process.pid, signal.SIGTERM)
        process.wait(timeout=5)
    except ProcessLookupError:
        process.wait()
    except subprocess.TimeoutExpired:
        try:
            os.killpg(process.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        process.wait()


def run_one(item, index, total, root, stop, interval):
    if stop.is_set():
        raise CampaignCancelled("Campaign interrupted")
    path = Path(item["output"]); path.mkdir(parents=True, exist_ok=True)
    write_json(path / "experiment.json", item)
    print(f"[{index}/{total}] {item['case']} run {item['run']}", flush=True)
    started = time.monotonic(); heartbeat_at = started + interval
    process = None
    try:
        with (path / "stdout.log").open("w") as log:
            if stop.is_set():
                raise CampaignCancelled("Campaign interrupted")
            process = subprocess.Popen(item["command"], cwd=root, stdout=log,
                                       stderr=subprocess.STDOUT, start_new_session=True)
            while process.poll() is None:
                if stop.is_set():
                    raise CampaignCancelled("Campaign interrupted")
                try:
                    process.wait(timeout=min(1.0, interval))
                except subprocess.TimeoutExpired:
                    now = time.monotonic()
                    if now >= heartbeat_at:
                        try:
                            status = run_progress(path, item.get("options", {}).get("numRounds", 20))
                        except (OSError, ValueError, TypeError):
                            status = "progress temporarily unavailable"
                        print(f"    {item['case']} run {item['run']}: running "
                              f"{elapsed_text(now-started)}; {status}", flush=True)
                        heartbeat_at = now + interval
        if stop.is_set():
            raise CampaignCancelled("Campaign interrupted")
        if process.returncode:
            raise CampaignError(f"Simulation failed ({process.returncode}); see {path / 'stdout.log'}")
        if not list(path.rglob("rounds.csv")):
            raise CampaignError(f"No round output: {path}")
        write_json(path / "DONE.json", dict(signature=item["signature"], returncode=0))
        print(f"[{index}/{total}] finished {item['case']} run {item['run']} "
              f"in {elapsed_text(time.monotonic()-started)}", flush=True)
    finally:
        if process is not None and process.poll() is None:
            _terminate_owned(process)


def execute_plan(plan, root, workers=1, interval=15, stop=None):
    stop = stop if stop is not None else threading.Event()
    pending = []
    for index, item in enumerate(plan, 1):
        if item.get("skip"):
            print(f"[{index}/{len(plan)}] resume {item['case']} run {item['run']}", flush=True)
        else:
            pending.append((index, item))
    iterator = iter(pending)
    originals = {}
    if threading.current_thread() is threading.main_thread():
        for signum in (signal.SIGINT, signal.SIGTERM):
            originals[signum] = signal.signal(signum, lambda *_: stop.set())
    pool = ThreadPoolExecutor(max_workers=workers)
    active = {}
    error = None
    try:
        def submit_one():
            if stop.is_set():
                return
            entry = next(iterator, None)
            if entry is not None:
                index, item = entry
                active[pool.submit(run_one, item, index, len(plan), root, stop, interval)] = entry

        for _ in range(workers):
            submit_one()
        while active and not stop.is_set():
            finished, _ = wait(active, timeout=0.5, return_when=FIRST_COMPLETED)
            for future in finished:
                active.pop(future)
                try:
                    future.result()
                except BaseException as failure:
                    error = failure; stop.set()
            if not stop.is_set():
                for _ in finished:
                    submit_one()
        if stop.is_set():
            raise error or CampaignCancelled("Campaign interrupted; completed runs were preserved. "
                                             "Resume with --retry-incomplete to restart partial runs.")
    except BaseException:
        stop.set()
        raise
    finally:
        stop.set()
        pool.shutdown(wait=True, cancel_futures=True)
        for signum, handler in originals.items():
            signal.signal(signum, handler)
