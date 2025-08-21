#ifndef _ACCOUNT_FILTER_HELPER_
#define _ACCOUNT_FILTER_HELPER_

#include "order_info.h"
#include "rms_error.h"
#include "rms_base.h"
#include "cash_im_data.h"

struct AccountFilter;
class AccountFilterHelper
{
public:
	AccountFilterHelper(const AccountFilter* filter, const OrderInfo& order, std::string& error_msg);
	RMSErrCode ValidateOrder(bool buy_new);

	RMSErrCode CheckLimitAndMargin(int margin_type, const CashImData& cash_im, double order_value_delta, const char* product);

private:
	RMSErrCode AllowToBuySell(bool buy_new);

	RMSErrCode CheckCalcMode(int margin_type, double im, double prev_im,double cash, double prev_cash, const char* product);
	bool CheckBuyLimit(double charge_value);
	bool CheckSellLimit(double charge_value);
	bool CheckMarginLoadLimit();
	
	//net loss limit check
	RMSErrCode CheckNetLossLimit(double charge_value);

	//net exposure limit check
	RMSErrCode CheckNetExposureLimit(double charge_value);

	//max_ord_qty limit check
	RMSErrCode CheckMaxOrdQtyLimit();

	//max_ord_val limit check
	RMSErrCode CheckMaxOrdValLimit(double charge_value);

	static const int kAllowedToBuy = MASK(0);
	static const int kAllowedToSell = MASK(1);
	static const int kAllowedToShortSell = MASK(2);

	const AccountFilter* _filter;
	const OrderInfo& _order;
	std::string& _error_msg;
};

#endif