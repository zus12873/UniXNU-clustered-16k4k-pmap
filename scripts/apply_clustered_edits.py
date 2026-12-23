#!/usr/bin/env python3
"""Apply Clustered 16K-on-4K source edits to a prepared xnu-12377 baseline tree."""
from __future__ import annotations

import argparse
import shutil
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parent
SRC = REPO / "src" / "xnu"


def replace_once(path: Path, old: str, new: str) -> None:
    text = path.read_text()
    if old not in text:
        raise SystemExit(f"{path}: anchor not found:\n{old[:180]}")
    if text.count(old) != 1:
        raise SystemExit(f"{path}: anchor is not unique ({text.count(old)} matches)")
    path.write_text(text.replace(old, new, 1))


def replace_all(path: Path, old: str, new: str) -> int:
    text = path.read_text()
    count = text.count(old)
    if count == 0:
        raise SystemExit(f"{path}: pattern not found: {old}")
    path.write_text(text.replace(old, new))
    return count


def copy_new_files(tree: Path) -> None:
    mapping = {
        SRC / "osfmk/arm/pmap/pmap_clustered.h": tree / "osfmk/arm/pmap/pmap_clustered.h",
        SRC / "osfmk/arm/pmap/pmap_clustered.c": tree / "osfmk/arm/pmap/pmap_clustered.c",
        SRC / "osfmk/arm64/clustered_tlbi.h": tree / "osfmk/arm64/clustered_tlbi.h",
    }
    for src, dst in mapping.items():
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src, dst)


def phase1(tree: Path) -> None:
    bcm = tree / "pexpert/pexpert/arm64/BCM2837.h"
    replace_once(
        bcm,
        "#if defined(XNU_ARM64_16K_PAGES) && XNU_ARM64_16K_PAGES\n",
        """#ifndef XNU_CLUSTERED_16K_ON_4K
#define XNU_CLUSTERED_16K_ON_4K 0
#endif
#ifndef XNU_PMAP_TT_SLAB_4IN1
#define XNU_PMAP_TT_SLAB_4IN1 0
#endif
#ifndef XNU_PMAP_CONT_64K
#define XNU_PMAP_CONT_64K 0
#endif

#if defined(XNU_CLUSTERED_16K_ON_4K) && XNU_CLUSTERED_16K_ON_4K
/*
 * Clustered 16K-on-4K: keep the 4 KiB hardware granule (SM8850P / Gunyah EL2)
 * while advertising a 16 KiB VM/userspace ABI. Native 16 KiB TCR granules stay off.
 */
#if defined(XNU_ARM64_16K_PAGES) && XNU_ARM64_16K_PAGES
#error "Clustered 16K-on-4K requires CONFIG_XNU_ARM64_16K_PAGES=n (4 KiB TCR granule)"
#endif
#define VM_PAGE_SHIFT 14
#define HW_PAGE_SHIFT 12
#define ARM_PARAMETERIZED_PMAP 1
#endif

#if defined(XNU_ARM64_16K_PAGES) && XNU_ARM64_16K_PAGES
""",
    )

    makeinc = tree / "makedefs/MakeInc.def"
    replace_once(
        makeinc,
        "SFLAGS_GEN = -D__ASSEMBLER__ -DASSEMBLER $(OTHER_CFLAGS) \\\n"
        "\t     $(filter -DXNU_ARM64_16K_PAGES=1,$(CFLAGS_EXTRA))\n",
        "SFLAGS_GEN = -D__ASSEMBLER__ -DASSEMBLER $(OTHER_CFLAGS) \\\n"
        "\t     $(filter -DXNU_ARM64_16K_PAGES=1,$(CFLAGS_EXTRA)) \\\n"
        "\t     $(filter -DXNU_CLUSTERED_16K_ON_4K=1,$(CFLAGS_EXTRA))\n",
    )

    arm_init = tree / "osfmk/arm/arm_init.c"
    replace_once(
        arm_init,
        "#if !defined(APPLE_ARM64_ARCH_FAMILY) && !__ARM_16K_PG__\n"
        "\t\tPAGE_SHIFT_CONST = ARM_PGSHIFT;\n",
        "#if defined(XNU_CLUSTERED_16K_ON_4K) && XNU_CLUSTERED_16K_ON_4K\n"
        "\t\t/* Logical 16 KiB VM page; hardware granule remains ARM_PGSHIFT=12. */\n"
        "\t\tPAGE_SHIFT_CONST = VM_PAGE_SHIFT;\n"
        "#elif !defined(APPLE_ARM64_ARCH_FAMILY) && !__ARM_16K_PG__\n"
        "\t\tPAGE_SHIFT_CONST = ARM_PGSHIFT;\n",
    )
    replace_once(
        arm_init,
        "#if !defined(APPLE_ARM64_ARCH_FAMILY) && !__ARM_16K_PG__\n"
        "\t\tpage_shift_user32 = ARM_PGSHIFT;\n",
        "#if defined(XNU_CLUSTERED_16K_ON_4K) && XNU_CLUSTERED_16K_ON_4K\n"
        "\t\tpage_shift_user32 = VM_PAGE_SHIFT;\n"
        "#elif !defined(APPLE_ARM64_ARCH_FAMILY) && !__ARM_16K_PG__\n"
        "\t\tpage_shift_user32 = ARM_PGSHIFT;\n",
    )

    abi_old = "#if !defined(APPLE_ARM64_ARCH_FAMILY) && !__ARM_16K_PG__"
    abi_new = (
        "#if !defined(APPLE_ARM64_ARCH_FAMILY) && !__ARM_16K_PG__ && "
        "!(defined(XNU_CLUSTERED_16K_ON_4K) && XNU_CLUSTERED_16K_ON_4K)"
    )
    for rel in (
        "bsd/kern/mach_loader.c",
        "osfmk/arm/commpage/commpage.c",
        "osfmk/vm/vm_shared_region.c",
        "osfmk/vm/vm_shared_region_internal.h",
        "osfmk/vm/vm_shared_region_pager.c",
    ):
        replace_all(tree / rel, abi_old, abi_new)

    dyld = tree / "osfmk/ipc/mach_kernelrpc.c"
    replace_once(
        dyld,
        "(size & alignment_mask) != 0 || vm_map_page_shift(task->map) != 12) {",
        "(size & alignment_mask) != 0 || vm_map_page_shift(task->map) != "
        "((defined(XNU_CLUSTERED_16K_ON_4K) && XNU_CLUSTERED_16K_ON_4K) ? 14 : 12)) {",
    )

    proc = tree / "osfmk/arm64/proc_reg.h"
    replace_once(
        proc,
        "#if !defined(__ARM_16K_PG__) && XNU_TARGET_OS_OSX\n"
        "#define T0SZ_USER    17ULL\n"
        "#define TCR_EL1_USER ((TCR_EL1_BOOT & ~(TCR_T0SZ_MASK << TCR_T0SZ_SHIFT)) | (T0SZ_USER << TCR_T0SZ_SHIFT))\n",
        "#if defined(XNU_CLUSTERED_16K_ON_4K) && XNU_CLUSTERED_16K_ON_4K\n"
        "/*\n"
        " * Clustered mode keeps iceland's proven 4 KiB TCR granules:\n"
        " *   TG0 = 0b00 (4 KiB), TG1 = 0b10 (4 KiB).\n"
        " * iceland start.s currently builds L1-rooted tables for T0SZ_BOOT=25 / T0SZ_USER=17.\n"
        " * A 48-bit T0SZ=16 / T1SZ=16 walk starts at L0 and is NOT enabled here: Gunyah EL2\n"
        " * must first be shown to allow the wider TCR, and start.s must grow L0 tables.\n"
        " * See docs/gunyah-el2-tcr.md.\n"
        " */\n"
        "#define T0SZ_USER    17ULL\n"
        "#define TCR_EL1_USER ((TCR_EL1_BOOT & ~(TCR_T0SZ_MASK << TCR_T0SZ_SHIFT)) | (T0SZ_USER << TCR_T0SZ_SHIFT))\n"
        "#define CLUSTERED_TCR_TG0_4K 1\n"
        "#define CLUSTERED_TCR_TG1_4K 1\n"
        "#elif !defined(__ARM_16K_PG__) && XNU_TARGET_OS_OSX\n"
        "#define T0SZ_USER    17ULL\n"
        "#define TCR_EL1_USER ((TCR_EL1_BOOT & ~(TCR_T0SZ_MASK << TCR_T0SZ_SHIFT)) | (T0SZ_USER << TCR_T0SZ_SHIFT))\n",
    )

    start = tree / "osfmk/arm64/start.s"
    replace_once(
        start,
        "\tMOV64\tx1, TCR_EL1_BOOT\n",
        "#if defined(XNU_CLUSTERED_16K_ON_4K) && XNU_CLUSTERED_16K_ON_4K\n"
        "\t// Clustered 16K-on-4K keeps TCR_EL1_BOOT 4 KiB granules (TG0=0, TG1=2).\n"
        "\t// Do not program 16 KiB TG bits: SM8850P + Gunyah EL2 rejected TGran16 on this board.\n"
        "#endif\n"
        "\tMOV64\tx1, TCR_EL1_BOOT\n",
    )

    geom = tree / "osfmk/arm/pmap/pmap_pt_geometry.h"
    text = geom.read_text()
    if "pmap_clustered.h" not in text:
        geom.write_text(
            text.rstrip()
            + "\n\n#if defined(XNU_CLUSTERED_16K_ON_4K) && XNU_CLUSTERED_16K_ON_4K\n"
            + '#include <arm/pmap/pmap_clustered.h>\n'
            + "#endif\n"
        )

    files = tree / "osfmk/conf/files.arm64"
    replace_once(
        files,
        "osfmk/arm/pmap/pmap.c\t\t\toptional nos_arm_pmap\n",
        "osfmk/arm/pmap/pmap.c\t\t\toptional nos_arm_pmap\n"
        "osfmk/arm/pmap/pmap_clustered.c\t\toptional nos_arm_pmap\n",
    )

    pmap = tree / "osfmk/arm/pmap/pmap.c"
    replace_once(
        pmap,
        "#include <arm/pmap/pmap_internal.h>\n",
        "#include <arm/pmap/pmap_internal.h>\n"
        "#if defined(XNU_CLUSTERED_16K_ON_4K) && XNU_CLUSTERED_16K_ON_4K\n"
        "#include <arm/pmap/pmap_clustered.h>\n"
        "#endif\n",
    )
    replace_once(
        pmap,
        "\tvalidate_pmap_mutable(pmap);\n\n#if XNU_MONITOR\n"
        "\tif (__improbable((options & PMAP_OPTIONS_NOWAIT) == 0)) {\n"
        "\t\tpanic(\"%s called without PMAP_OPTIONS_NOWAIT set\", __func__);\n"
        "\t}\n#endif\n\n"
        "\t__unused const pt_attr_t * const pt_attr = pmap_get_pt_attr(pmap);\n\n"
        "\tif (__improbable(v & pt_attr_leaf_offmask(pt_attr))) {\n",
        "\tvalidate_pmap_mutable(pmap);\n\n#if XNU_MONITOR\n"
        "\tif (__improbable((options & PMAP_OPTIONS_NOWAIT) == 0)) {\n"
        "\t\tpanic(\"%s called without PMAP_OPTIONS_NOWAIT set\", __func__);\n"
        "\t}\n#endif\n\n"
        "\t__unused const pt_attr_t * const pt_attr = pmap_get_pt_attr(pmap);\n\n"
        "#if defined(XNU_CLUSTERED_16K_ON_4K) && XNU_CLUSTERED_16K_ON_4K\n"
        "\tif (__improbable(!clustered_l3_index_aligned(v, 4))) {\n"
        "\t\tpanic(\"%s: clustered 16K VA 0x%llx base_idx %% 4 != 0\", __func__, (unsigned long long)v);\n"
        "\t}\n"
        "#endif\n"
        "\tif (__improbable(v & pt_attr_leaf_offmask(pt_attr))) {\n",
    )
    # The leaf alignment check uses pt_attr which is 4K; PAGE_RATIO expands later.
    # Also relax the 4K-only VA check when clustered: VM pages are 16K aligned via PAGE_SHIFT.
    replace_once(
        pmap,
        "\tif (__improbable(v & pt_attr_leaf_offmask(pt_attr))) {\n"
        "\t\tpanic(\"%s: pmap %p v 0x%llx not page-aligned\",\n"
        "\t\t    __func__, pmap, (unsigned long long)v);\n"
        "\t}\n",
        "#if defined(XNU_CLUSTERED_16K_ON_4K) && XNU_CLUSTERED_16K_ON_4K\n"
        "\tif (__improbable(v & ((1ULL << VM_PAGE_SHIFT) - 1))) {\n"
        "\t\tpanic(\"%s: pmap %p v 0x%llx not 16K aligned\",\n"
        "\t\t    __func__, pmap, (unsigned long long)v);\n"
        "\t}\n"
        "#else\n"
        "\tif (__improbable(v & pt_attr_leaf_offmask(pt_attr))) {\n"
        "\t\tpanic(\"%s: pmap %p v 0x%llx not page-aligned\",\n"
        "\t\t    __func__, pmap, (unsigned long long)v);\n"
        "\t}\n"
        "#endif\n",
    )

    # Append 4K IO helper after pmap_enter_options
    marker = "\treturn pmap_enter_options_addr(pmap, v, ((pmap_paddr_t)pn) << PAGE_SHIFT, prot, fault_type, flags, wired, options, arg, mapping_type);\n}\n"
    replace_once(
        pmap,
        marker,
        marker
        + "\n#if defined(XNU_CLUSTERED_16K_ON_4K) && XNU_CLUSTERED_16K_ON_4K\n"
        + "/* 4 KiB kernel I/O mapping; implemented in pmap_clustered.c */\n"
        + "extern kern_return_t pmap_enter_4k_io(pmap_t pmap, vm_map_address_t va_4k,\n"
        + "    pmap_paddr_t pa_4k, vm_prot_t prot, unsigned int attr);\n"
        + "#endif\n",
    )

    ubc = tree / "bsd/kern/ubc_subr.c"
    # Force native 16K hashes when clustered: the 4K derived cache stays compiled out
    # unless XNU_NATIVE_CS_HASH_CACHE is explicitly 1, which the overlay sets to 0.
    if "CLUSTERED_CS_NATIVE_16K" not in ubc.read_text():
        text = ubc.read_text()
        ubc.write_text(
            "/* CLUSTERED_CS_NATIVE_16K: clustered builds set XNU_NATIVE_CS_HASH_CACHE=0. */\n"
            + text
        )


def phase2(tree: Path) -> None:
    pmap = tree / "osfmk/arm/pmap/pmap.c"
    replace_once(
        pmap,
        "\tpa = pmap_vtophys(pmap, va);\n\n"
        "\tif (pmap != kernel_pmap) {\n"
        "\t\tpmap_unlock(pmap, PMAP_LOCK_SHARED);\n"
        "\t}\n\n"
        "\treturn pa;\n"
        "}\n",
        "\tpa = pmap_vtophys(pmap, va);\n\n"
        "\tif (pmap != kernel_pmap) {\n"
        "\t\tpmap_unlock(pmap, PMAP_LOCK_SHARED);\n"
        "\t}\n\n"
        "#if defined(XNU_CLUSTERED_16K_ON_4K) && XNU_CLUSTERED_16K_ON_4K\n"
        "\t/* Clustered find_pa returns the 16K frame base plus the 4K sub-offset. */\n"
        "\tpa = clustered_find_pa_adjust(va, pa);\n"
        "#endif\n"
        "\treturn pa;\n"
        "}\n",
    )

    vminit = tree / "osfmk/arm64/arm_vm_init.c"
    replace_once(
        vminit,
        "\tarm_vm_physmap_init(args);\n",
        "#if defined(XNU_CLUSTERED_16K_ON_4K) && XNU_CLUSTERED_16K_ON_4K\n"
        "\tclustered_validate_iceland_carveouts();\n"
        "#endif\n"
        "\tarm_vm_physmap_init(args);\n",
    )
    # include header
    text = vminit.read_text()
    if "pmap_clustered.h" not in text:
        vminit.write_text(
            text.replace(
                "#include <arm64/proc_reg.h>\n",
                "#include <arm64/proc_reg.h>\n"
                "#if defined(XNU_CLUSTERED_16K_ON_4K) && XNU_CLUSTERED_16K_ON_4K\n"
                "#include <arm/pmap/pmap_clustered.h>\n"
                "#endif\n",
                1,
            )
        )

    tlb = tree / "osfmk/arm64/tlb.h"
    text = tlb.read_text()
    if "clustered_tlbi.h" not in text:
        tlb.write_text(
            text
            + "\n#if defined(XNU_CLUSTERED_16K_ON_4K) && XNU_CLUSTERED_16K_ON_4K\n"
            + "#include <arm64/clustered_tlbi.h>\n"
            + "#endif\n"
        )


def phase3(tree: Path) -> None:
    sleh = tree / "osfmk/arm64/sleh.c"
    replace_once(
        sleh,
        "\t\tif (result != KERN_SUCCESS) {\n\n"
        "\t\t\t{\n"
        "\t\t\t\t/* We have to fault the page in */\n"
        "\t\t\t\tresult = vm_fault(map, vm_fault_addr, fault_type,\n",
        "\t\tif (result != KERN_SUCCESS) {\n\n"
        "\t\t\t{\n"
        "#if defined(XNU_CLUSTERED_16K_ON_4K) && XNU_CLUSTERED_16K_ON_4K\n"
        "\t\t\t\tif (clustered_bbm_retry_fault(vm_fault_addr)) {\n"
        "\t\t\t\t\treturn;\n"
        "\t\t\t\t}\n"
        "#endif\n"
        "\t\t\t\t/* We have to fault the page in */\n"
        "\t\t\t\tresult = vm_fault(map, vm_fault_addr, fault_type,\n",
    )
    text = sleh.read_text()
    if "pmap_clustered.h" not in text:
        sleh.write_text(
            text.replace(
                "#include <vm/vm_fault.h>\n",
                "#include <vm/vm_fault.h>\n"
                "#if defined(XNU_CLUSTERED_16K_ON_4K) && XNU_CLUSTERED_16K_ON_4K\n"
                "#include <arm/pmap/pmap_clustered.h>\n"
                "#endif\n",
                1,
            )
        )

    vmf = tree / "osfmk/vm/vm_fault.c"
    replace_once(
        vmf,
        "\treturn vm_fault_internal(map, vaddr, fault_type, wire_tag,\n"
        "\t           caller_pmap, caller_pmap_addr,\n"
        "\t           NULL, &fault_info, NULL);\n"
        "}\n",
        "#if defined(XNU_CLUSTERED_16K_ON_4K) && XNU_CLUSTERED_16K_ON_4K\n"
        "\tif (clustered_bbm_retry_fault(vaddr)) {\n"
        "\t\treturn KERN_SUCCESS;\n"
        "\t}\n"
        "#endif\n"
        "\treturn vm_fault_internal(map, vaddr, fault_type, wire_tag,\n"
        "\t           caller_pmap, caller_pmap_addr,\n"
        "\t           NULL, &fault_info, NULL);\n"
        "}\n",
    )
    text = vmf.read_text()
    if "pmap_clustered.h" not in text:
        vmf.write_text(
            text.replace(
                "#include <kern/task.h>\n",
                "#include <kern/task.h>\n"
                "#if defined(XNU_CLUSTERED_16K_ON_4K) && XNU_CLUSTERED_16K_ON_4K\n"
                "#include <arm/pmap/pmap_clustered.h>\n"
                "#endif\n",
                1,
            )
        )


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("tree")
    parser.add_argument("--phase", type=int, choices=(1, 2, 3), required=True)
    args = parser.parse_args()
    tree = Path(args.tree)
    if args.phase == 1:
        copy_new_files(tree)
        phase1(tree)
    elif args.phase == 2:
        copy_new_files(tree)
        phase2(tree)
    elif args.phase == 3:
        phase3(tree)


if __name__ == "__main__":
    main()
