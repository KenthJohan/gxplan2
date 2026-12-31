"""Recheck the three saved device profiles and every indexed layout without Vulkan."""

from itertools import product
from pathlib import Path
import sys


def fields(line: str) -> dict[str, str]:
    return dict(word.split("=", 1) for word in line.split() if "=" in word)


def check(root: Path, icd: str, vendor: int, masks: tuple[int, int, int]) -> None:
    raw = (root / f"{icd}.log").read_text().splitlines()
    inventory = (root / "checks" / f"{icd}-info.log").read_text()
    info = {}
    for line in inventory.splitlines():
        if "=" in line:
            key, value = line.split("=", 1)
            info[key.strip()] = value.strip()
    assert raw[0].startswith("validation=VK_LAYER_KHRONOS_validation ")
    assert raw[1] == "device=" + info["deviceName"]
    device = fields(raw[2])
    assert int(device["vendor"], 0) == int(info["vendorID"], 0) == vendor
    assert int(device["id"], 0) == int(info["deviceID"], 0)
    assert device["api"] == info["apiVersion"].split()[0]
    assert int(device["maxDrawIndirectCount"]) == int(info["maxDrawIndirectCount"]) >= 20000
    assert raw[3] == f'driver={info["driverName"]} {info["driverInfo"]}'
    assert raw[4] == "VK_EXT_device_generated_commands=1 VK_KHR_maintenance5=1"
    stages = fields(raw[5])
    assert tuple(int(stages[k], 0) for k in ("commands", "pipelineBinding", "shaderBinding")) == masks
    assert stages["inputModes"] == "0x3"
    for encoding in ("VULKAN", "DXGI"):
        assert f"INDIRECT_COMMANDS_INPUT_MODE_{encoding}_INDEX_BUFFER_EXT" in inventory
    limits = {k: int(v) for k, v in fields(raw[6]).items()}
    assert limits == {
        "tokens": int(info["maxIndirectCommandsTokenCount"]),
        "offset": int(info["maxIndirectCommandsTokenOffset"]),
        "stride": int(info["maxIndirectCommandsIndirectStride"]),
        "sequences": int(info["maxIndirectSequenceCount"]),
        "pipelines": int(info["maxIndirectPipelineCount"]),
        "shaders": int(info["maxIndirectShaderObjectCount"]),
        "countToken": int(info["deviceGeneratedCommandsMultiDrawIndirectCount"] == "true"),
        "transformFeedback": int(info["deviceGeneratedCommandsTransformFeedback"] == "true"),
    }
    assert limits["countToken"] == 1
    features = dict.fromkeys(("dgc", "dynamicLayout", "maintenance5", "address", "rendering",
                              "firstInstance", "multiDraw", "drawCount"), "1")
    for name in ("deviceGeneratedCommands", "dynamicGeneratedPipelineLayout", "maintenance5",
                 "bufferDeviceAddress", "dynamicRendering", "drawIndirectFirstInstance",
                 "multiDrawIndirect", "drawIndirectCount"):
        assert info[name] == "true"
    assert raw[7].startswith("supported ") and fields(raw[7]) == features
    assert raw[8].startswith("enabled ") and fields(raw[8]) == features | {"dynamicLayout": "0", "family": "0"}
    assert raw[9] == "entryPoints=ok" and raw[-1] == "validationErrors=0"

    # Stage bits 0x01 and 0x10 are vertex and fragment. The shader object
    # mask cannot qualify a pipeline set. Check the first and last slots.
    rows = raw[10:-1]
    paths = ["fixed"]
    if masks[1] & 0x11 == 0x11:
        paths.append("select")
        capacity = limits["pipelines"]
        assert capacity >= 2
        rows.remove(f"capacity={capacity} populated=0,{capacity - 1}")
    else:
        rows.remove("path=select unsupported=pipelineBinding")

    # EXT token enum, byte offset. The COUNT payload is an address and
    # two words. An inline indexed command occupies five words.
    prefixes = {
        ("fixed", False): [],
        ("fixed", True): [(4, 0), (3, 16)],
        ("select", False): [(0, 0)],
        ("select", True): [(0, 0), (4, 4), (3, 20)],
    }
    pending = set(product(paths, range(3), ("indexed", "count")))
    for line in rows:
        row = fields(line)
        path, mode, action = row["path"], int(row["mode"]), row["action"]
        pending.remove((path, mode, action))
        prefix = prefixes[path, bool(mode)]
        offset = 4 * (path == "select") + 32 * bool(mode)
        counted = action == "count"
        tokens = prefix + [(7 if counted else 5, offset)]
        assert row["tokenTypes"] == ",".join(str(t) for t, _ in tokens)
        assert row["offsets"] == ",".join(str(o) for _, o in tokens)
        assert row["stages"] == "0x11" and row["setStages"] == ("0x11" if path == "select" else "0")
        assert int(row["tokens"]) == len(tokens) <= limits["tokens"]
        assert offset <= limits["offset"]
        assert int(row["stride"]) == offset + (16 if counted else 20) <= limits["stride"]
        assert int(row["maxSequences"]) == (1 if counted else limits["sequences"])
        assert int(row["maxDraws"]) == (20000 if counted else 0)
        if int(row["bytes"]):
            assert int(row["alignment"]) > 0 and int(row["types"], 0) != 0
    assert not pending
    print(f"{icd} verified {len(rows)} layouts, paths {' '.join(paths)}")


if __name__ == "__main__":
    if not __debug__:
        sys.exit("Run without -O to check assertions")
    directory = Path(sys.argv[1])
    check(directory, "nvidia", 0x10DE, (0xFF, 0xFF, 0xFF))
    check(directory, "radeon", 0x1002, (0x3FFF, 0x20, 0x20))
    check(directory, "lvp", 0x10005, (0x7FFFFFFF,) * 3)
