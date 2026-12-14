#ifndef TOOLKIT_CLI_H
#define TOOLKIT_CLI_H

/* Shared v2.2 command dispatch. Each platform supplies the cmd_* handlers. */
#ifdef _WIN32
typedef wchar_t arg_t;
#define ARG(x) L##x
#define arg_compare _wcsicmp
#define arg_number wcstol
#else
typedef char arg_t;
#define ARG(x) x
#define arg_compare strcasecmp
#define arg_number strtol
#endif

static int parse_weight_pct(const arg_t *s, int *out_pct) {
    if (!s || !*s) return 0;
    arg_t *end = NULL;
    long v = arg_number(s, &end, 10);
    if (*end != '\0' || v < 50 || v > 250) return 0;
    *out_pct = (int)v;
    return 1;
}

static int dispatch_command(int argc, arg_t **argv) {
    if (arg_compare(argv[1], ARG("--help")) == 0 || arg_compare(argv[1], ARG("-h")) == 0 || arg_compare(argv[1], ARG("help")) == 0) {
        print_usage();
        return 0;
    }
    if (arg_compare(argv[1], ARG("report")) == 0) return cmd_diagnose(1);
    if (arg_compare(argv[1], ARG("diagnose")) == 0) {
        int rep = (argc >= 3 && arg_compare(argv[2], ARG("--report")) == 0);
        return cmd_diagnose(rep);
    }
    if (arg_compare(argv[1], ARG("check-reapply")) == 0) return cmd_check_reapply();
    if (arg_compare(argv[1], ARG("apply")) == 0) {
        int allow_non_dell = 0, allow_turing = 0, force_static_6w = 0, msvdd_pct = 125, nvvdd_pct = 150;
        for (int i = 2; i < argc; ++i) {
            if (arg_compare(argv[i], ARG("--allow-non-dell")) == 0) allow_non_dell = 1;
            else if (arg_compare(argv[i], ARG("--allow-turing")) == 0) allow_turing = 1;
            else if (arg_compare(argv[i], ARG("--static-6w")) == 0) force_static_6w = 1;
            else if (arg_compare(argv[i], ARG("--msvdd-weight")) == 0 && i + 1 < argc) {
                if (!parse_weight_pct(argv[++i], &msvdd_pct)) { fprintf(stderr, "ERROR: --msvdd-weight must be 50..250.\n"); return 1; }
            } else if (arg_compare(argv[i], ARG("--nvvdd-weight")) == 0 && i + 1 < argc) {
                if (!parse_weight_pct(argv[++i], &nvvdd_pct)) { fprintf(stderr, "ERROR: --nvvdd-weight must be 50..250.\n"); return 1; }
            } else { print_usage(); return 1; }
        }
        return cmd_apply(allow_non_dell, allow_turing, force_static_6w, msvdd_pct, nvvdd_pct);
    }
    if (arg_compare(argv[1], ARG("rollback")) == 0) {
        int is_auto = (argc >= 3 && arg_compare(argv[2], ARG("--auto")) == 0);
        return cmd_rollback(is_auto);
    }
    if (arg_compare(argv[1], ARG("guard-loop")) == 0) return cmd_guard_loop();
    if (arg_compare(argv[1], ARG("enable-guard")) == 0) return cmd_toggle_guard(1);
    if (arg_compare(argv[1], ARG("disable-guard")) == 0) return cmd_toggle_guard(0);
    if (arg_compare(argv[1], ARG("build-offline")) == 0) {
        int force_static_6w = 0, msvdd_pct = 125, nvvdd_pct = 150;
        const arg_t *in_p = NULL, *out_p = NULL;
        for (int i = 2; i < argc; ++i) {
            if (arg_compare(argv[i], ARG("--static-6w")) == 0) force_static_6w = 1;
            else if (arg_compare(argv[i], ARG("--msvdd-weight")) == 0 && i + 1 < argc) {
                if (!parse_weight_pct(argv[++i], &msvdd_pct)) { fprintf(stderr, "ERROR: --msvdd-weight must be 50..250.\n"); return 1; }
            } else if (arg_compare(argv[i], ARG("--nvvdd-weight")) == 0 && i + 1 < argc) {
                if (!parse_weight_pct(argv[++i], &nvvdd_pct)) { fprintf(stderr, "ERROR: --nvvdd-weight must be 50..250.\n"); return 1; }
            } else if (!in_p) in_p = argv[i];
            else if (!out_p) out_p = argv[i];
            else { print_usage(); return 1; }
        }
        if (in_p && out_p) return cmd_build_offline(in_p, out_p, force_static_6w, msvdd_pct, nvvdd_pct);
    }
    print_usage();
    return 1;
}

static char menu_choice(void) {
    printf("\n=== NVIDIA RTX Mobile 210 MHz Fix v2.2 (%s) ===\n",
           is_running_as_admin() ? "Administrator" : "Standard User");
    printf("1. Diagnose GPU & VBIOS Topology (Read-Only)\n");
    printf("2. Apply 210 MHz Fix (v2.2 Full Live Telemetry + Auto-Fallback, 60s Rollback)\n");
    printf("3. Disable Fix & Restore Stock VBIOS\n");
    printf("4. Enable 87 C Thermal Watchdog\n");
    printf("5. Disable Thermal Watchdog\n");
    printf("6. Apply v1 Static 6W Fallback (if NVVDD sensor faulty)\n");
    printf("Q. Quit\n");
    printf("Choice: ");
    fflush(stdout);

    char buf[32] = {0};
    if (!fgets(buf, sizeof(buf), stdin)) return 'Q';
    return (char)toupper((unsigned char)buf[0]);
}

#endif
