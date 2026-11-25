# One-time conversion of the local htdemucs weights to a CoreML model for STEM SIIQ's native stem engine.
# Run with the STEM SIIQ venv:  ~/Library/Application\ Support/STEM\ SIIQ/venv/bin/python Tools/export_coreml.py <out_dir>
# The STFT / iSTFT and segment overlap-add live in C++ (Source/StemEngine.mm); this model is the network in between.
import sys, os, math, json
import torch, numpy as np
from demucs.pretrained import get_model

out_dir = sys.argv[1] if len(sys.argv) > 1 else "."
bag = get_model("htdemucs")
m = bag.models[0].eval().float()
SR = m.samplerate
L = int(float(m.segment) * SR)               # 343980 samples (7.8 s)
HL, NFFT = m.hop_length, m.nfft              # 1024, 4096
T = int(math.ceil(L / HL))                   # 336 frames
FQ = NFFT // 2                               # 2048 bins (last bin dropped)
S = len(m.sources)


def _std(x, dims):
    mean = x.mean(dim=dims, keepdim=True)
    n = 1
    for d in dims: n *= x.shape[d]
    var = ((x - mean) ** 2).sum(dim=dims, keepdim=True) / (n - 1)
    return mean, torch.sqrt(var)


class Core(torch.nn.Module):
    """HTDemucs.forward without the spectrogram front/back end (cac=True, so masking is a reshape)."""
    def __init__(self, m):
        super().__init__()
        self.m = m

    def forward(self, mix, zc):
        m = self.m
        x = zc
        B, C, Fq, Tn = x.shape
        mean, std = _std(x, (1, 2, 3))
        x = (x - mean) / (1e-5 + std)
        xt = mix
        meant, stdt = _std(xt, (1, 2))
        xt = (xt - meant) / (1e-5 + stdt)

        saved, saved_t, lengths, lengths_t = [], [], [], []
        for idx, encode in enumerate(m.encoder):
            lengths.append(x.shape[-1])
            inject = None
            if idx < len(m.tencoder):
                lengths_t.append(xt.shape[-1])
                tenc = m.tencoder[idx]
                xt = tenc(xt)
                if not tenc.empty: saved_t.append(xt)
                else: inject = xt
            x = encode(x, inject)
            if idx == 0 and m.freq_emb is not None:
                frs = torch.arange(x.shape[-2], device=x.device)
                emb = m.freq_emb(frs).t()[None, :, :, None].expand_as(x)
                x = x + m.freq_emb_scale * emb
            saved.append(x)
        if m.crosstransformer:
            if m.bottom_channels:
                b, c, f, t = x.shape
                x = x.reshape(b, c, f * t)
                x = m.channel_upsampler(x)
                x = x.reshape(b, x.shape[1], f, t)
                xt = m.channel_upsampler_t(xt)
            x, xt = m.crosstransformer(x, xt)
            if m.bottom_channels:
                x = x.reshape(b, x.shape[1], f * t)
                x = m.channel_downsampler(x)
                x = x.reshape(b, x.shape[1], f, t)
                xt = m.channel_downsampler_t(xt)
        for idx, decode in enumerate(m.decoder):
            skip = saved.pop(-1)
            x, pre = decode(x, skip, lengths.pop(-1))
            offset = m.depth - len(m.tdecoder)
            if idx >= offset:
                tdec = m.tdecoder[idx - offset]
                length_t = lengths_t.pop(-1)
                if tdec.empty:
                    pre = pre[:, :, 0]
                    xt, _ = tdec(pre, None, length_t)
                else:
                    skip = saved_t.pop(-1)
                    xt, _ = tdec(xt, skip, length_t)
        x = x.view(B, S, -1, Fq, Tn) * std[:, None] + mean[:, None]
        xt = xt.view(B, S, -1, mix.shape[-1]) * stdt[:, None] + meant[:, None]
        return x, xt


if __name__ == "__main__":
    import coremltools as ct
    torch.backends.mha.set_fastpath_enabled(False)   # trace the plain attention math, not the fused kernel
    core = Core(m).eval()
    mix = torch.randn(1, 2, L) * 0.1
    zc = torch.randn(1, 4, FQ, T) * 0.1
    with torch.no_grad():
        traced = torch.jit.trace(core, (mix, zc), check_trace=False)
    mlm = ct.convert(traced,
                     inputs=[ct.TensorType(name="mix", shape=mix.shape), ct.TensorType(name="spec", shape=zc.shape)],
                     outputs=[ct.TensorType(name="freq"), ct.TensorType(name="time")],
                     compute_precision=ct.precision.FLOAT32,
                     minimum_deployment_target=ct.target.macOS13,
                     convert_to="mlprogram")
    os.makedirs(out_dir, exist_ok=True)
    pkg = os.path.join(out_dir, "htdemucs.mlpackage")
    mlm.save(pkg)
    json.dump({"sources": list(m.sources), "samplerate": SR, "segment": L, "hop": HL, "nfft": NFFT, "frames": T},
              open(os.path.join(out_dir, "htdemucs.json"), "w"))
    print("saved", pkg, m.sources)
