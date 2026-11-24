// SPDX-License-Identifier: GPL-2.0-only
// Serves the ADSP sensors PD (SSC) over FastRPC: file reads of the OEM sensor
// configs and registry, writes of the registry, and DSP library loads
// (sns_tppe.so), all through libadsp_default_listener from qualcomm/fastrpc.
// Same design as skrimix/pmaports-caihong device-oneplus-pineapple/caihong-sensors.c
// (opd2403-bringup @ ae00cd394de9); the files it serves are mapped in by
// caihong-sensors.service, so this program has no paths of its own.
#include <stdio.h>
#include <syslog.h>

/* Not declared in the installed fastrpc headers. */
extern int adsp_default_listener_start(int argc, char **argv);

int main(void)
{
	char *args[] = {"adsprpcd", "sensorspd", "adsp", NULL};

	openlog("caihong-sensors", LOG_PID, LOG_USER);

	/* Attaches to the sensors PD and serves until stopped. Any return is a
	 * failure (it can return 0 after an allocation failure), so systemd restarts. */
	int result = adsp_default_listener_start(3, args);
	fprintf(stderr, "sensor listener returned 0x%x\n", result);
	return 1;
}
