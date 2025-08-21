#ifndef __ACC_EXPIRY_WT_NO_RECALC_H__
#define __ACC_EXPIRY_WT_NO_RECALC_H__

#include "rms_rcd_distri_proxy.h"

// Expire the orders and positions under account.
// Will not cause recalculation of the account.
class AccExpiryWtNoRecalc
{
public:
	AccExpiryWtNoRecalc() {}
	~AccExpiryWtNoRecalc() {}

	bool Init(RMSRcdDistriProxy broadcast = RMSRcdDistriProxy(false));

public:
	// Requires to be in a transaction.
	// client_id and account can not be NULL.
	// Returns whether any orders/positions are expired.
	bool Run(const char *client_id, const char *account);
	bool ClearPositions();
private:
	bool NetOffPositions(const char* client_id, const char* account);
	bool IntradayImportAddNetOffPosition(Positions* pos, double open_qty, double open_price, signed char side);
	RMSRcdDistriProxy broadcast;
};

#endif