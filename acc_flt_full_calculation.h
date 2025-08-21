#ifndef __ACC_FLT_FULL_CALCULATION_H__
#define __ACC_FLT_FULL_CALCULATION_H__

#include "rms_rcd_distri_proxy.h"

class AccFltFullCalculation
{
public:
	static bool Run(const char *client_id, const char *account, const char *trader, bool recursive, RMSRcdDistriProxy broadcast, bool is_init = false, bool full_or_delta_import = true);
	static bool ResetAcctFilter(const char *path);
	static bool ReCalculateGroup(const char *path, RMSRcdDistriProxy broadcast);

private:
	AccFltFullCalculation() {}
	~AccFltFullCalculation() {}

	static bool Run(const char *client_id, const char *account, bool recursive, RMSRcdDistriProxy broadcast, bool is_init = false, bool full_or_delta_import = true);
};

#endif
