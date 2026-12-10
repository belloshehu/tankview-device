Import("env")
import os
import subprocess


def _safe_git_short_sha(project_dir):
    try:
        out = subprocess.check_output(
            ["git", "rev-parse", "--short=8", "HEAD"],
            cwd=project_dir,
            stderr=subprocess.DEVNULL,
            timeout=5,
        )
        sha = out.decode("ascii", errors="ignore").strip()
        if sha and all(c in "0123456789abcdefABCDEF" for c in sha):
            return sha.lower()
    except Exception:
        pass
    return "nogit"


def _safe_build_id(project_dir):
    override = os.environ.get("TANKVIEW_BUILD_ID", "").strip()
    if override and len(override) <= 24 and all(c.isalnum() or c in "-_." for c in override):
        return override
    # Deterministic commit-timestamp build ID for reproducible builds & SCons object caching
    try:
        out = subprocess.check_output(
            ["git", "show", "-s", "--format=%cd", "--date=format:%Y%m%d%H%M", "HEAD"],
            cwd=project_dir,
            stderr=subprocess.DEVNULL,
            timeout=5,
        )
        ts = out.decode("ascii", errors="ignore").strip()
        if ts and ts.isdigit():
            return ts
    except Exception:
        pass
    return "202612050000"


project_dir = env.subst("$PROJECT_DIR")
git_sha = _safe_git_short_sha(project_dir)
build_id = _safe_build_id(project_dir)

# Sanitized build metadata only — never expose host paths, OS usernames, or secrets.
env.Append(
    CPPDEFINES=[
        ("TANKVIEW_GIT_COMMIT_STR", '\\"{}\\"'.format(git_sha)),
        ("TANKVIEW_BUILD_ID_STR", '\\"{}\\"'.format(build_id)),
    ]
)

# Optional external production public key header (never committed to source control)
prod_key_header = os.path.join(project_dir, "include", "ota_keys_prod.h")
if os.path.isfile(prod_key_header):
    env.Append(CPPDEFINES=[("TANKVIEW_HAS_PROD_OTA_KEY", 1)])
