"""Test guests as overlays of a read-only image (~/aros-sdk POLICY section 6).

A run never copies the reference image. The guest directory is an overlay
mount: the image is the read-only lower layer, and WORKDIR/upper receives
everything the run writes (programs copied into C:, edited configuration, the
script's output). The image is never written and runs stay independent.

The mount lives in the runner's private mount namespace (unshare -m), so it
goes away with the runner however the run ends. What the run produced stays
in WORKDIR/upper, with the image's path in WORKDIR/layers.txt, enough to
compose the same guest again for a look.

Where an overlay cannot be mounted (no mount namespace, as with
AROS_HOST_TAP=1, or no overlayfs), compose() falls back to a full copy and
says so in its output and in layers.txt, as the policy requires.
"""
import os
import shutil
import subprocess


def compose(image, work):
    """Make WORKDIR/AROS the guest; returns (path, mode), mode 'overlay' or 'copy'."""
    image = os.path.realpath(image)
    sysd = os.path.join(work, "AROS")
    upper, scratch = os.path.join(work, "upper"), os.path.join(work, "ovl-work")
    for d in (sysd, upper, scratch):
        os.makedirs(d)
    r = subprocess.run(["mount", "-t", "overlay", "overlay", "-o",
                        f"lowerdir={image},upperdir={upper},workdir={scratch}", sysd],
                       capture_output=True, text=True)
    if r.returncode == 0:
        mode = "overlay"
    else:
        os.rmdir(sysd); shutil.rmtree(upper); shutil.rmtree(scratch)
        print(f"guest_overlay: overlay unavailable ({r.stderr.strip()}); FULL COPY of the image "
              "for this run (POLICY section 6 fallback)", flush=True)
        subprocess.run(["cp", "-a", "--reflink=auto", image, sysd], check=True)
        mode = "copy"
    with open(os.path.join(work, "layers.txt"), "w") as f:
        f.write(f"mode={mode}\nlower={image}\n")
        if mode == "overlay":
            f.write(f"upper={upper}\n")
    return sysd, mode


def release(work, sysd, mode, keep=False):
    """Unmount the overlay (WORKDIR/upper stays), or remove the copy unless keep."""
    if mode == "overlay":
        if subprocess.run(["umount", sysd], capture_output=True).returncode:
            subprocess.run(["umount", "-l", sysd])
        shutil.rmtree(os.path.join(work, "ovl-work"), ignore_errors=True)
        try:
            os.rmdir(sysd)
        except OSError:
            pass
    elif not keep:
        shutil.rmtree(sysd)
