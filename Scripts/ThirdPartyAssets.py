# Third-party asset sources (SourceData/ThirdParty/third_party_assets.json): checks the manifest, installs the local-only
# packs into this worktree and keeps restricted content out of Git.
#   python -B Scripts/ThirdPartyAssets.py check    manifest rules + no local-only content in the Git index, staged files or LFS
#   python -B Scripts/ThirdPartyAssets.py link     link Content/ThirdParty/Fab to $LD_THIRDPARTY_ROOT/Fab (a directory junction,
#                                                  so every worktree shares one copy) and report which local-only packs are present
# Exit code 1 on any problem; every problem is printed.
import json, os, posixpath, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MANIFEST = os.path.join(ROOT, "SourceData", "ThirdParty", "third_party_assets.json")
LOCAL = "Content/ThirdParty/Fab"
RIGHTS = ("acquisition_cost", "commercial_use", "ai_input", "ai_training", "public_source_redistribution", "private_collaborator_sharing")
DOMAIN_MANIFESTS = {"SourceData/Art/art_assets.json": "art", "SourceData/Audio/audio_cues.json": "audio"}


def load():
    with open(MANIFEST, encoding="utf-8") as handle:
        return json.load(handle)


def git(*args):
    out = subprocess.run(["git", *args], cwd=ROOT, capture_output=True, text=True, encoding="utf-8")
    out.check_returncode()
    if "-z" in args:
        if out.stdout and not out.stdout.endswith("\0"):
            raise ValueError("Git returned an unterminated path listing")
        return out.stdout.split("\0")[:-1] if out.stdout else []
    return out.stdout.splitlines()


def is_local_only_path(path):
    return (isinstance(path, str) and ":" not in path
            and posixpath.normpath(path.replace("\\", "/")).startswith(LOCAL + "/"))


def check():
    try:
        doc = load()
    except (OSError, UnicodeError, json.JSONDecodeError) as error:
        print(f"PROBLEM could not read third-party manifest: {error}")
        return False
    if not isinstance(doc, dict) or not isinstance(doc.get("assets"), list):
        print("PROBLEM third-party manifest: assets must be an array")
        return False
    problems, ids = [], {}
    for asset in doc["assets"]:
        if not isinstance(asset, dict) or not isinstance(asset.get("id"), str) or not asset["id"].strip():
            problems.append("third-party manifest: each asset needs a non-empty id")
            continue
        name = asset["id"]
        if name in ids:
            problems.append(f"{name}: duplicate id")
        else:
            ids[name] = asset
        rights = asset.get("rights", {})
        if not isinstance(rights, dict):
            problems.append(f"{name}: rights must be an object")
            rights = {}
        for key in RIGHTS:
            if not rights.get(key):
                problems.append(f"{name}: rights.{key} missing")
        public = str(rights.get("public_source_redistribution", "")).startswith("yes")
        if asset.get("storage") not in ("tracked", "local-only"):
            problems.append(f"{name}: storage must be tracked or local-only")
        elif not public and asset["storage"] != "local-only":
            problems.append(f"{name}: no public redistribution, so storage must be local-only")
        adapted = asset.get("adapted_paths", [])
        if adapted is None:
            adapted = []
        if not isinstance(adapted, list):
            problems.append(f"{name}: adapted_paths must be an array")
            adapted = []
        for path in [asset.get("original_path")] + adapted:
            if path is None or path == "":
                continue
            if not isinstance(path, str):
                problems.append(f"{name}: asset path must be a string: {path!r}")
            elif asset.get("storage") == "local-only" and not is_local_only_path(path):
                problems.append(f"{name}: local-only content must live under {LOCAL}/: {path}")
    # Each non-project domain pack has a matching registry entry, and each registry link resolves back to it.
    domain_ids = {}
    for path, domain in DOMAIN_MANIFESTS.items():
        try:
            with open(os.path.join(ROOT, path), encoding="utf-8") as handle:
                content = json.load(handle)
        except (OSError, UnicodeError, json.JSONDecodeError) as error:
            problems.append(f"could not read domain manifest {path}: {error}")
            continue
        if not isinstance(content, dict) or not isinstance(content.get("packs"), list):
            problems.append(f"{path}: packs must be an array")
            continue
        packs = content["packs"]
        domain_ids[path] = set()
        for pack in packs:
            if not isinstance(pack, dict) or not isinstance(pack.get("id"), str) or not pack["id"].strip():
                problems.append(f"{path}: each pack needs a non-empty id")
                continue
            name = pack["id"]
            if name in domain_ids[path]:
                problems.append(f"{path}: duplicate pack id {name}")
            domain_ids[path].add(name)
            if str(pack.get("license", "")).startswith("Project-owned"):
                continue
            if name not in ids:
                problems.append(f"{path} pack {name} ({domain}) is not in the third-party manifest")
            elif ids[name].get("domain_manifest") != f"{path}#packs/{name}":
                problems.append(f"{name}: domain_manifest must point to {path}#packs/{name}")
    for name, asset in ids.items():
        reference = asset.get("domain_manifest")
        if reference is None:
            continue
        path, separator, target = reference.partition("#packs/") if isinstance(reference, str) else ("", "", "")
        if not separator or path not in DOMAIN_MANIFESTS or target != name:
            problems.append(f"{name}: invalid domain_manifest: {reference!r}")
        elif path in domain_ids and target not in domain_ids[path]:
            problems.append(f"{name}: domain_manifest pack not found: {reference}")
    # Restricted content never enters Git: tracked, staged or in LFS.
    for args, what in ((("ls-files", "-z", "--", LOCAL), "tracked"),
                       (("diff", "--cached", "--name-only", "-z", "--", LOCAL), "staged"),
                       (("lfs", "ls-files", "--json"), "in Git LFS")):
        try:
            listing = git(*args)
            if what == "in Git LFS":
                data = json.loads("\n".join(listing))
                if not isinstance(data, dict) or "files" not in data:
                    raise ValueError("Git LFS listing is missing files")
                files = data["files"]
                if files is None:
                    listing = []
                elif isinstance(files, list) and all(
                        isinstance(item, dict) and isinstance(item.get("name"), str) and item["name"]
                        for item in files):
                    listing = [item["name"] for item in files]
                else:
                    raise ValueError("Git LFS listing has invalid files")
        except (OSError, subprocess.SubprocessError, ValueError) as error:
            detail = str(error)
            if isinstance(error, subprocess.CalledProcessError) and error.stderr:
                detail += f": {error.stderr.strip()}"
            problems.append(f"could not check restricted content {what}: {detail}")
            continue
        for path in listing:
            if path.replace("\\", "/").startswith(LOCAL + "/"):
                problems.append(f"restricted content {what}: {path}")
    try:
        with open(os.path.join(ROOT, ".gitignore"), encoding="utf-8") as handle:
            if not any(line.strip() == "/" + LOCAL + "/" for line in handle):
                problems.append(f".gitignore does not ignore /{LOCAL}/")
    except (OSError, UnicodeError) as error:
        problems.append(f"could not read .gitignore: {error}")
    for problem in problems:
        print("PROBLEM", problem)
    print(f"third-party manifest: {len(doc['assets'])} assets, {len(problems)} problems")
    return not problems


def link():
    doc = load()
    store = os.environ.get("LD_THIRDPARTY_ROOT", "")
    target = os.path.join(ROOT, *LOCAL.split("/"))
    wanted = [a for a in doc["assets"] if a.get("storage") == "local-only"
              and a.get("original_path") is not None and a.get("original_path") != ""]
    invalid = [a for a in wanted if not is_local_only_path(a["original_path"])]
    if invalid:
        for asset in invalid:
            print(f"PROBLEM {asset['id']}: local-only content must live under {LOCAL}/: {asset['original_path']}")
        return False
    if not store:
        print("LD_THIRDPARTY_ROOT is not set: local-only packs cannot be installed." if wanted else "No local-only pack is installed yet.")
        return not wanted
    source = os.path.join(store, "Fab")
    os.makedirs(source, exist_ok=True)
    if not os.path.exists(target):
        os.makedirs(os.path.dirname(target), exist_ok=True)
        if os.name == "nt":
            result = subprocess.run(["cmd", "/c", "mklink", "/J", target, source], capture_output=True, text=True)
        else:
            os.symlink(source, target)
            result = subprocess.CompletedProcess([], 0)
        if result.returncode != 0:
            print("PROBLEM could not link", target, "->", source, result.stdout, result.stderr)
            return False
        print("linked", target, "->", source)
    missing = [a["id"] for a in wanted if not os.path.isdir(
        os.path.join(ROOT, *posixpath.normpath(a["original_path"].replace("\\", "/")).split("/")))]
    for name in missing:
        print("MISSING local-only pack", name)
    print(f"local-only packs: {len(wanted) - len(missing)} present, {len(missing)} missing")
    return not missing


if __name__ == "__main__":
    command = sys.argv[1] if len(sys.argv) > 1 else "check"
    sys.exit(0 if {"check": check, "link": link}[command]() else 1)
