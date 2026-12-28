#!/usr/bin/env bash
set -euo pipefail

mode="${1:---all}"
repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"

usage() {
    cat >&2 <<USAGE
Usage: $0 [--all|--static|--firmware]

Environment:
  ACTIONLINT=fetch    (default) use ACTIONLINT_BIN, actionlint on PATH, or the
                      cached binary; otherwise download the checksum-pinned release.
  ACTIONLINT=offline  never download; use a local binary if one exists, otherwise
                      report "actionlint: SKIPPED" and continue.
  ACTIONLINT=<path>   use this actionlint executable.
  ACTIONLINT_BIN      preinstalled actionlint, honoured by fetch and offline.
USAGE
}

# Print the actionlint executable to use, or nothing when offline mode finds none.
resolve_actionlint() {
    local mode="${ACTIONLINT:-fetch}"
    local candidate

    case "${mode}" in
        fetch|offline) ;;
        *)
            if [[ -f "${mode}" && -x "${mode}" ]]; then
                printf '%s\n' "${mode}"
                return 0
            fi
            echo "ERROR: ACTIONLINT must be fetch, offline, or an executable path (got '${mode}')" >&2
            return 2
            ;;
    esac

    candidate="${ACTIONLINT_BIN:-}"
    if [[ -z "${candidate}" ]]; then
        candidate="$(command -v actionlint || true)"
    fi
    if [[ -n "${candidate}" && -x "${candidate}" ]]; then
        printf '%s\n' "${candidate}"
        return 0
    fi
    if [[ "${mode}" == "offline" ]]; then
        ./tools/install-actionlint.sh --cached-only || true
        return 0
    fi
    ./tools/install-actionlint.sh
}

run_static_checks() {
    local actionlint_bin
    local actionlint_skipped=0
    local test_dir
    local dead_strip_flag

    # Apple ld does not accept --gc-sections; -dead_strip is the equivalent.
    dead_strip_flag="-Wl,--gc-sections"
    if [[ "$(uname -s)" == "Darwin" ]]; then
        dead_strip_flag="-Wl,-dead_strip"
    fi

    python3 tools/check_repo.py
    # The verse set lives in a component, not under main/, so its Chinese
    # strings need the same glyph coverage gate as the application sources.
    python3 tools/check_glyphs.py \
        --sources main \
        --sources components/verse_life \
        --sources components/verse_archive

    actionlint_bin="$(resolve_actionlint)"
    if [[ -n "${actionlint_bin}" ]]; then
        "${actionlint_bin}" -color .github/workflows/*.yml
        echo "actionlint: PASS"
    else
        actionlint_skipped=1
        echo "actionlint: SKIPPED (offline mode: ACTIONLINT=offline and no local binary)"
    fi

    test_dir="$(mktemp -d /tmp/ai-passport-host-tests.XXXXXX)"
    # The baseline hardware-test demo (marked by main/demo.h) carries its own
    # host tests. Derivative application branches replace the demo and may
    # remove it entirely, so its tests run only while the demo is present; a
    # partly removed demo still fails because each test compiles its sources.
    local demo_present=0
    if [[ -f main/demo.h ]]; then
        demo_present=1
    fi
    if [[ "${demo_present}" == 1 ]]; then
        "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -Imain \
            tests/test_ui_pixel_math.c main/ui_pixel_math.c \
            -o "${test_dir}/test_ui_pixel_math"
        "${test_dir}/test_ui_pixel_math"
        "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -Imain \
            tests/test_demo_navigation.c main/demo_navigation.c \
            -o "${test_dir}/test_demo_navigation"
        "${test_dir}/test_demo_navigation"
    fi
    # key_guard.h is reusable; test its behaviour whenever a branch keeps it.
    if [[ -f main/key_guard.h ]]; then
        "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -Imain \
            tests/test_key_guard.c -o "${test_dir}/test_key_guard"
        "${test_dir}/test_key_guard"
    fi
    if [[ -f components/identity_store/src/identity_store.c ]]; then
        "${CC:-cc}" -std=c11 -Wall -Wextra -Werror \
            -Icomponents/identity_store/include \
            tests/test_identity_store.c components/identity_store/src/identity_store.c \
            -o "${test_dir}/test_identity_store"
        "${test_dir}/test_identity_store"
        "${CC:-cc}" -std=c11 -Wall -Wextra -Werror \
            -Icomponents/identity_store/include -Icomponents/consensus/include \
            tests/test_identity_store_recovery.c \
            components/identity_store/src/identity_store.c \
            components/consensus/src/consensus.c \
            -o "${test_dir}/test_identity_store_recovery"
        "${test_dir}/test_identity_store_recovery"
    fi
    if [[ -f components/passport_card/src/passport_card.c ]]; then
        "${CC:-cc}" -std=c11 -Wall -Wextra -Werror \
            -Icomponents/passport_card/include \
            tests/test_passport_card.c components/passport_card/src/passport_card.c \
            -o "${test_dir}/test_passport_card"
        "${test_dir}/test_passport_card"
    fi
    # Layer-0 identity card text: pure C, no IDF/LVGL dependency.
    if [[ -f main/identity_card_text.c ]]; then
        "${CC:-cc}" -std=c11 -Wall -Wextra -Werror \
            -Imain -Icomponents/consensus/include \
            tests/test_identity_card_text.c main/identity_card_text.c \
            components/consensus/src/consensus.c \
            -o "${test_dir}/test_identity_card_text"
        "${test_dir}/test_identity_card_text"
    fi
    # Stance Compass: pure C, no IDF/LVGL dependency.
    if [[ -f components/stance/src/stance.c ]]; then
        "${CC:-cc}" -std=c11 -Wall -Wextra -Werror \
            -Icomponents/stance/include \
            tests/test_stance.c components/stance/src/stance.c \
            components/stance/src/stance_store.c \
            -o "${test_dir}/test_stance"
        "${test_dir}/test_stance"
    fi
    # Verse Life: pure C, no IDF/LVGL dependency.
    if [[ -f components/verse_life/src/verse_life.c ]]; then
        "${CC:-cc}" -std=c11 -Wall -Wextra -Werror \
            -Icomponents/verse_life/include \
            tests/test_verse_life.c components/verse_life/src/verse_life.c \
            components/verse_life/src/verse_content.c \
            -o "${test_dir}/test_verse_life"
        "${test_dir}/test_verse_life"
    fi
    # Verse Scroll archive: pure C, no IDF dependency.
    if [[ -f components/verse_archive/src/verse_archive.c ]]; then
        "${CC:-cc}" -std=c11 -Wall -Wextra -Werror \
            -Icomponents/verse_archive/include \
            tests/test_verse_archive.c components/verse_archive/src/verse_archive.c \
            -o "${test_dir}/test_verse_archive"
        "${test_dir}/test_verse_archive"
    fi
    # Verse Life screen layouts: pure C, no IDF/LVGL dependency.
    if [[ -f main/verse_app_text.c ]]; then
        "${CC:-cc}" -std=c11 -Wall -Wextra -Werror \
            -Imain -Icomponents/verse_life/include -Icomponents/verse_archive/include \
            tests/test_verse_app_text.c main/verse_app_text.c \
            components/verse_life/src/verse_life.c \
            components/verse_life/src/verse_content.c \
            components/verse_archive/src/verse_archive.c \
            -o "${test_dir}/test_verse_app_text"
        "${test_dir}/test_verse_app_text"
    fi
    # device-link-v1 分帧器：纯 C，无 IDF/Arduino 依赖；向量由 tools/vectors2h.py 生成
    if [[ -f components/device_link/src/device_link_frame.c ]]; then
        mkdir -p "${test_dir}/include"
        PYTHONDONTWRITEBYTECODE=1 python3 tools/vectors2h.py \
            --json tests/vectors/device-link-v1.vectors.json \
            --out "${test_dir}/include/device_link_vectors.h"
        "${CC:-cc}" -std=c11 -Wall -Wextra -Werror \
            -Icomponents/device_link/include -I"${test_dir}/include" \
            tests/test_device_link_frame.c components/device_link/src/device_link_frame.c \
            -o "${test_dir}/test_device_link_frame"
        "${test_dir}/test_device_link_frame"
        "${CC:-cc}" -std=c11 -Wall -Wextra -Werror \
            -Icomponents/device_link/include -I"${test_dir}/include" \
            tests/test_device_link_session.c \
            components/device_link/src/device_link_session.c \
            components/device_link/src/device_link_json.c \
            components/device_link/src/device_link_frame.c \
            -o "${test_dir}/test_device_link_session"
        "${test_dir}/test_device_link_session"
        "${CC:-cc}" -std=c11 -Wall -Wextra -Werror \
            -Icomponents/device_link/include \
            tests/test_device_link_uuids.c components/device_link/src/device_link_uuids.c \
            -o "${test_dir}/test_device_link_uuids"
        "${test_dir}/test_device_link_uuids"
    fi
    # 板间链路（穿戴终端 ↔ 高资源实验板）：纯 C，无 IDF/Arduino 依赖。
    # 单元测试 + 10% 丢包 + 1% 重复的主机仿真。
    if [[ -f components/board_link/src/board_link.c ]]; then
        "${CC:-cc}" -std=c11 -Wall -Wextra -Werror \
            -Icomponents/board_link/include -Icomponents/device_link/include \
            tests/test_board_link.c components/board_link/src/board_link.c \
            components/device_link/src/device_link_json.c \
            components/device_link/src/device_link_frame.c \
            -o "${test_dir}/test_board_link"
        "${test_dir}/test_board_link"
        "${CC:-cc}" -std=c11 -Wall -Wextra -Werror \
            -Icomponents/board_link/include -Icomponents/device_link/include -Itests \
            tests/test_board_link_sim.c tests/board_link_sim.c \
            components/board_link/src/board_link.c \
            components/device_link/src/device_link_json.c \
            components/device_link/src/device_link_frame.c \
            -o "${test_dir}/test_board_link_sim"
        "${test_dir}/test_board_link_sim"
    fi
    # 共存预算判定：纯 C，无 IDF 依赖。测的是「Wi-Fi + ESP-NOW 与 NimBLE 同跑」
    # 还剩多少堆、能不能下结论。
    if [[ -f components/coex_probe/src/coex_probe_logic.c ]]; then
        "${CC:-cc}" -std=c11 -Wall -Wextra -Werror \
            -Icomponents/coex_probe/include \
            tests/test_coex_probe.c components/coex_probe/src/coex_probe_logic.c \
            -o "${test_dir}/test_coex_probe"
        "${test_dir}/test_coex_probe"
    fi
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -Icomponents/bsp/src \
        tests/test_bsp_display_rounding.c components/bsp/src/bsp_display_rounding.c \
        -o "${test_dir}/test_bsp_display_rounding"
    "${test_dir}/test_bsp_display_rounding"
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -Icomponents/bsp/include \
        tests/test_bsp_display_capture.c components/bsp/src/bsp_display_capture.c \
        -o "${test_dir}/test_bsp_display_capture"
    "${test_dir}/test_bsp_display_capture"
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -Icomponents/bsp/src \
        tests/test_bsp_es8311_sleep_check.c components/bsp/src/bsp_es8311_sleep_check.c \
        -o "${test_dir}/test_bsp_es8311_sleep_check"
    "${test_dir}/test_bsp_es8311_sleep_check"
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror \
        -Itests/battery_stubs -Itests/bsp_stubs -Icomponents/bsp/include \
        tests/test_bsp_battery.c -o "${test_dir}/test_bsp_battery"
    "${test_dir}/test_bsp_battery"
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror \
        -Itests/battery_stubs -Itests/bsp_stubs -Icomponents/bsp/include \
        tests/test_bsp_motion.c components/bsp/src/bsp_motion.c \
        -o "${test_dir}/test_bsp_motion"
    "${test_dir}/test_bsp_motion"
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror \
        -Itests/bsp_stubs -Icomponents/bsp/include \
        tests/test_bsp_button.c -o "${test_dir}/test_bsp_button"
    "${test_dir}/test_bsp_button"
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror \
        -Itests/bsp_stubs -Icomponents/bsp/include \
        tests/test_bsp_lvgl_init.c components/bsp/src/bsp_display_rounding.c \
        components/bsp/src/bsp_display_capture.c \
        -o "${test_dir}/test_bsp_lvgl_init"
    "${test_dir}/test_bsp_lvgl_init"
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror \
        -Itests/audio_stubs -Icomponents/bsp/include -Icomponents/bsp/src \
        tests/test_bsp_audio_recovery.c components/bsp/src/bsp_es8311_sleep_check.c \
        -o "${test_dir}/test_bsp_audio_recovery"
    "${test_dir}/test_bsp_audio_recovery"
    if [[ "${demo_present}" == 1 ]]; then
        for demo in audio low_power ble wifi; do
            "${CC:-cc}" -std=c11 -Wall -Wextra -Werror \
                -ffunction-sections -fdata-sections -Itests/demo_stubs -Imain \
                "tests/test_demo_${demo}_runtime.c" "${dead_strip_flag}" \
                -o "${test_dir}/test_demo_${demo}_runtime"
            "${test_dir}/test_demo_${demo}_runtime"
        done
    fi
    PYTHONDONTWRITEBYTECODE=1 python3 tests/test_battery_profile.py
    PYTHONDONTWRITEBYTECODE=1 python3 tests/test_ntag_card.py
    PYTHONDONTWRITEBYTECODE=1 python3 tests/test_link_start_contract.py
    if [[ "${demo_present}" == 1 ]]; then
        PYTHONDONTWRITEBYTECODE=1 python3 tests/test_deep_sleep_contract.py
        PYTHONDONTWRITEBYTECODE=1 python3 tests/test_key_wake_contract.py
    fi
    PYTHONDONTWRITEBYTECODE=1 python3 tests/test_check_repo.py
    PYTHONDONTWRITEBYTECODE=1 python3 tests/test_check_glyphs.py
    PYTHONDONTWRITEBYTECODE=1 python3 tests/test_verify_firmware.py
    PYTHONDONTWRITEBYTECODE=1 python3 tests/test_archive_firmware.py
    PYTHONDONTWRITEBYTECODE=1 python3 tests/test_install_passport_skills.py
    PYTHONDONTWRITEBYTECODE=1 python3 tests/test_ble_link_probe.py
    PYTHONDONTWRITEBYTECODE=1 python3 tests/test_coex_probe_host.py
    rm -rf "${test_dir}"
    echo "Host tests: PASS"
    if [[ "${demo_present}" != 1 ]]; then
        echo "Baseline demo tests: SKIPPED (main/demo.h is absent; report them as not run)"
    fi
    if [[ "${actionlint_skipped}" == 1 ]]; then
        echo "Static checks: PASS with actionlint SKIPPED (report it as not run)"
    fi
}

run_firmware_checks() (
    local validation_build_dir

    if ! command -v idf.py >/dev/null 2>&1; then
        echo "ERROR: idf.py is not available; activate ESP-IDF 5.5.3 first." >&2
        return 1
    fi

    validation_build_dir="$(mktemp -d /tmp/ai-passport-firmware.XXXXXX)"
    trap 'case "${validation_build_dir}" in /tmp/ai-passport-firmware.*) rm -rf -- "${validation_build_dir}" ;; esac' EXIT

    SDKCONFIG_DEFAULTS="${repo_root}/sdkconfig.defaults" \
        idf.py -B "${validation_build_dir}" \
        -D "SDKCONFIG=${validation_build_dir}/sdkconfig" build
    idf.py -B "${validation_build_dir}" merge-bin \
        -o "${validation_build_dir}/FoloToy-AI-Passport-full.bin"
    python3 tools/verify_firmware.py "${validation_build_dir}"
    PYTHONDONTWRITEBYTECODE=1 python3 tools/archive_firmware.py create \
        "${validation_build_dir}" --archive-root "${repo_root}/build/firmware"
    mkdir -p "${repo_root}/build"
    install -m 0644 \
        "${validation_build_dir}/FoloToy-AI-Passport-full.bin" \
        "${repo_root}/build/FoloToy-AI-Passport-full.bin"
    echo "Firmware build: PASS"
)

cd "${repo_root}"
case "${mode}" in
    --all)
        run_static_checks
        run_firmware_checks
        ;;
    --static)
        run_static_checks
        ;;
    --firmware)
        run_firmware_checks
        ;;
    -h|--help)
        usage
        ;;
    *)
        usage
        exit 2
        ;;
esac
