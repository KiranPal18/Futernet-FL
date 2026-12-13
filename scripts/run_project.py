#!/usr/bin/env python3
"""One command for tests -> experiments -> audit -> analysis. Explicit --execute required."""
import argparse
from pathlib import Path
import shlex
import signal
import subprocess
import sys
from run_experiments import ns3_python


def run_stage(command, cwd):
    """Give the campaign controller time to stop and reap its own workers."""
    process = subprocess.Popen(command, cwd=cwd)
    try:
        returncode = process.wait()
    except KeyboardInterrupt:
        original = signal.signal(signal.SIGINT, signal.SIG_IGN)
        try:
            if process.poll() is None:
                try:
                    process.send_signal(signal.SIGINT)
                except ProcessLookupError:
                    pass
                try:
                    process.wait(timeout=12)
                except subprocess.TimeoutExpired:
                    process.terminate()
                    try:
                        process.wait(timeout=8)
                    except subprocess.TimeoutExpired:
                        process.kill(); process.wait()
        finally:
            signal.signal(signal.SIGINT, original)
        raise
    if returncode:
        raise subprocess.CalledProcessError(returncode, command)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ns3-root",required=True,type=Path)
    parser.add_argument("--output-root",type=Path,default=Path("results/campaign"))
    parser.add_argument("--suite",choices=["validation","full"],default="full")
    parser.add_argument("--runs",type=int,default=5)
    parser.add_argument("--ns3-python",default=ns3_python())
    parser.add_argument("--plots",action="store_true")
    parser.add_argument("--resume",action="store_true")
    parser.add_argument("--retry-incomplete",action="store_true")
    parser.add_argument("--workers",type=int,default=1,
                        help="Independent simulation processes to run concurrently (1..64)")
    parser.add_argument("--execute",action="store_true")
    parser.add_argument("--progress-interval",type=float,default=15)
    args=parser.parse_args()
    if not 1 <= args.progress_interval <= 300:
        parser.error("--progress-interval must be 1..300 seconds")
    if not 1 <= args.workers <= 64:
        parser.error("--workers must be 1..64")
    if args.retry_incomplete and not args.resume:
        parser.error("--retry-incomplete requires --resume")
    if args.runs < 1:
        parser.error("--runs must be positive")
    root=args.ns3_root.expanduser().resolve(); output=args.output_root.expanduser().resolve()
    scripts=Path(__file__).resolve().parent
    commands=[
        ([args.ns3_python,str(root/"ns3"),"run","test-runner --suite=futurenet-fl --verbose","--no-build"],root),
        ([sys.executable,str(scripts/"run_experiments.py"),"--ns3-root",str(root),"--output-root",str(output),
          "--suite",args.suite,"--runs",str(args.runs),"--ns3-python",args.ns3_python,
          "--progress-interval",str(args.progress_interval),"--workers",str(args.workers),"--execute"]+
         (["--resume"] if args.resume else [])+
         (["--retry-incomplete"] if args.retry_incomplete else []),scripts.parent),
        ([sys.executable,str(scripts/"validate_results.py"),str(output)],scripts.parent),
        ([sys.executable,str(scripts/"analyze_results.py"),str(output)]+(["--plots"] if args.plots else []),scripts.parent),
    ]
    stages=("C++ test suite", "experiment campaign", "CSV validation", "result analysis")
    for stage,(command,cwd) in zip(stages,commands,strict=True):
        print(shlex.join(command),flush=True)
        if args.execute:
            try:
                run_stage(command,cwd)
            except KeyboardInterrupt:
                print("Workflow interrupted; worker cleanup finished. Completed runs were preserved.",
                      file=sys.stderr)
                raise SystemExit(130)
            except subprocess.CalledProcessError as error:
                print(f"Workflow stopped: {stage} failed with exit code {error.returncode}. "
                      "Later stages were not run. See the output above.",file=sys.stderr)
                raise SystemExit(error.returncode if error.returncode > 0 else 1)
            except OSError as error:
                print(f"Workflow stopped: could not start {stage}: {error}",file=sys.stderr)
                raise SystemExit(127)
    if not args.execute:
        print("PLAN ONLY. Add --execute after installing and building the module.")


if __name__ == "__main__":
    main()
