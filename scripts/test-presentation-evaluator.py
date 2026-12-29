#!/usr/bin/env python3
"""Camera-free checks for the isolated presentation evaluator's safety boundary."""
from pathlib import Path
import subprocess
import sys


def main():
    evaluator = str(Path(sys.argv[1]).resolve())
    help_result = subprocess.run([evaluator, "--help"], capture_output=True, text=True, timeout=3)
    assert help_result.returncode == 0 and "cannot unlock" in help_result.stdout
    base = [evaluator, "--model", "/dev/null", "--detector-model", "/dev/null"]
    for arguments in (
        ["--label", "bona_fide"],  # No camera consent, even with a valid label.
        ["--label", "invented", "--i-consent-camera"],
        ["--label", "photo", "--i-consent-camera", "--lighting", "invented"],
        ["--label", "photo", "--i-consent-camera", "--appearance", "invented"],
        ["--label", "photo", "--i-consent-camera", "--seconds", "6"],
        ["--synthetic-benchmark"],  # Model size is rejected before inference.
    ):
        result = subprocess.run(base + arguments, capture_output=True, text=True, timeout=3)
        assert result.returncode != 0, (arguments, result.stdout)
        assert "evaluation_status: failed" in result.stderr
        assert "inference_samples:" not in result.stdout
    print("presentation_evaluator_boundary: ok (consent, labels, bounds, missing model)")


if __name__ == "__main__":
    main()
