# Meltdeck launcher for Demucs: lets Apple-GPU (MPS) runs fall back to CPU for unsupported ops.
import os, sys
os.environ.setdefault("PYTORCH_ENABLE_MPS_FALLBACK", "1")
from demucs.separate import main
if __name__ == "__main__":
    main(sys.argv[1:])
