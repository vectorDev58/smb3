"""Generate interpreter bank guards and SMB3 callbacks from game.toml."""
import json
from pathlib import Path
import re
import sys
import tomllib
import zlib


def write_hook_tables(config, sites_path, callbacks_path):
    with Path(config).open("rb") as source:
        hooks = tomllib.load(source)["mod_function_hook"]
    sites = ["const CycHookSite cyc_native_hook_sites[] = {"]
    callbacks = []
    ids = set()
    for hook in hooks:
        hook_id, address, callback = hook["id"], hook["addr"], hook.get("callback")
        requires_ui = hook.get("requires_ui", False)
        if not re.fullmatch(r"[A-Za-z0-9_.-]{1,63}", hook_id) or hook_id in ids:
            raise ValueError(f"Invalid or duplicate hook ID: {hook_id}")
        ids.add(hook_id)
        if type(address) is not int or not 0 <= address <= 0xffff:
            raise ValueError(f"Invalid hook address: {hook_id}")
        if (not isinstance(callback, str) or not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", callback)
                or not isinstance(requires_ui, bool)):
            raise ValueError(f"Invalid hook callback: {hook_id}")
        signature = bytes.fromhex(hook["bytes"])
        if not 1 <= len(signature) <= 16:
            raise ValueError(f"Invalid bank signature: {hook_id}")
        site = f"{json.dumps(hook_id)}, 0x{address:04x}"
        sites.append(f"    {{ {site}, "
                     f"{len(signature)}, 0x{zlib.crc32(signature):08x}u }},")
        if requires_ui:
            callbacks.append("#ifdef CYC_WITH_RECOMP_UI")
        callbacks.append(f"    {{ {site}, {callback} }},")
        if requires_ui:
            callbacks.append("#endif")
    sites.extend(["};", f"const uint32_t cyc_native_hook_site_count = {len(hooks)}u;"])
    Path(sites_path).write_text("\n".join(sites) + "\n", encoding="ascii")
    Path(callbacks_path).write_text("\n".join(callbacks) + "\n", encoding="ascii")


if __name__ == "__main__":
    write_hook_tables(*sys.argv[1:])
