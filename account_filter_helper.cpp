#include "account_filter_helper.h"
#include "tbl_account_filter.h"
#include "tbl_instrument_filter.h"
#include "utilities.h"
#include "msg_constant.h"
#include "rms_mgr_ref.h"

/**
 * Constructor.
 *
 * @param[in] filter The account filter to be used.
 * @param[in] order The order to be checked.
 * @param[out] error_msg The error message if any error occurred.
 */
AccountFilterHelper::AccountFilterHelper(const AccountFilter* filter,
											   const OrderInfo& order, 
											   std::string& error_msg):
	_filter(filter),
	_order(order),
	_error_msg(error_msg)
{}

/**
 * Validate the order against the account filter.
 *
 * @param[in] buy_new If true, check against the buy limit; otherwise, check against the sell limit.
 *
 * @return RMS_SUCCESS if the order is valid, otherwise, RMS error code.
 */
RMSErrCode AccountFilterHelper::ValidateOrder(bool buy_new)
{
	RMSErrCode result = RMS_SUCCESS;

	// order type
	if(!Utilities::AllowOrderType(_order.ordertype(), _filter->authorized_order_type))
	{
		result = RMSLogRetError(_error_msg, INVALID_ORD_TYPE_FOR_ACC_FLT, (char)_order.ordertype(),
			_filter->path, _filter->client_id, _filter->account);
	}
	else
	{	
		// buy or sell
		result = AllowToBuySell(buy_new);
	}

	
	return result;
}

/**
 * Check the order against the account filter limit and margin.
 *
 * @param[in] margin_type The margin type to be used.
 * @param[in] cash_im The current cash and im data.
 * @param[in] order_value_delta The order value change.
 *
 * @return RMS_SUCCESS if the order is valid, otherwise, RMS error code.
 * 
 * Rahul + Feb 10,2025 + add parameter product, even pass to CheckCalcMode.
 */
RMSErrCode AccountFilterHelper::CheckLimitAndMargin(int margin_type, const CashImData& cash_im, double order_value_delta, const char* product)
{
	RMSErrCode result = RMS_SUCCESS;

	if(strcmp(_filter->path, "root") == 0 && !CFG->general.check_root_level) //if its root level in the tree, do not check
	{
		return result;
	}	

	double cash = cash_im.new_cash;
	double prev_cash = cash_im.cur_cash;
	double im = cash_im.new_im;
	double prev_im = cash_im.cur_im;

	RMSErrCode calcmode_result = CheckCalcMode(margin_type,im,prev_im,cash,prev_cash,product);

	real8 charge_value = (margin_type == InsFlt::kNonMarginProduct)? order_value_delta : im;

	if( _order.side() == SIDE_BUY)
	{
		//RMSErrCode buylimit_result = CheckBuyLimit(charge_value);
		bool buylimit_result = CheckBuyLimit(charge_value);
		if(BIT_CONTAINS(_filter->limit_mode, MASK(0)))   // fund AND buy limit
		{
			if( !((result=calcmode_result) == RMS_SUCCESS &&
				buylimit_result == true))
			{
				if (calcmode_result != RMS_SUCCESS)
					return calcmode_result;

				// Overriding the result with buy limit result
				if (!buylimit_result)
				{
					return RMSLogRetError(_error_msg, VALUE_LIMIT_EXCEEDED_ACCT,
						"AccFlt Buy", charge_value, _filter->path);
				}
			}
		}
		else	// fund OR buy limit
		{
			if( !((result=calcmode_result) == RMS_SUCCESS ||
				buylimit_result == true))
			{
				if (calcmode_result != RMS_SUCCESS)
					return calcmode_result;

				// Overriding the result with buy limit result
				if (!buylimit_result)
				{
					return RMSLogRetError(_error_msg, VALUE_LIMIT_EXCEEDED_ACCT,
						"AccFlt Buy", charge_value, _filter->path);
				}
			}
		}
	}
	else if( _order.side() == SIDE_SELL || _order.side() == SIDE_SHORT_SELL )
	{
		//RMSErrCode selllimit_result = CheckSellLimit(charge_value);
		bool selllimit_result = CheckSellLimit(charge_value);
		if(BIT_CONTAINS(_filter->limit_mode, MASK(1)))
		{
			if( !((result=calcmode_result) == RMS_SUCCESS &&
				selllimit_result == true))
			{
				if (calcmode_result != RMS_SUCCESS)
					return calcmode_result;

				if (!selllimit_result)
				{
					return RMSLogRetError(_error_msg, VALUE_LIMIT_EXCEEDED_ACCT,
						"AccFlt Sell", charge_value, _filter->path);
				}
			}
		}
		else
		{
			if( !((result=calcmode_result) == RMS_SUCCESS ||
				selllimit_result == true))
			{
				if (calcmode_result != RMS_SUCCESS)
					return calcmode_result;
				if (!selllimit_result)
				{
					return RMSLogRetError(_error_msg, VALUE_LIMIT_EXCEEDED_ACCT,
						"AccFlt Sell", charge_value, _filter->path);
				}
			}
		}
	}

	//RMSErrCode marginlimit_result=CheckMarginLoadLimit();
	bool marginlimit_result = CheckMarginLoadLimit();
	if(BIT_CONTAINS(_filter->limit_mode, MASK(2)))
	{
		if( !((result) == RMS_SUCCESS &&
			marginlimit_result == true))
		{
			return RMSLogRetError(_error_msg, VALUE_LIMIT_EXCEEDED_ACCT,
				"Margin Load Limit", _filter->loan_limit + _filter->cash_balance, _filter->path);
		}
	}
	else
	{
		if( !((result) == RMS_SUCCESS ||
			marginlimit_result == true))
		{
			return RMSLogRetError(_error_msg, VALUE_LIMIT_EXCEEDED_ACCT,
				"Margin Load Limit", _filter->loan_limit + _filter->cash_balance, _filter->path);
		}
	}
	
	//check loss limit
	if( BIT_CONTAINS(_filter->limit_mode,MASK(3)) )
	{
		result = CheckNetLossLimit(charge_value);
	}
	
	//check net exposure limit
	if( (RMS_SUCCESS==result) && BIT_CONTAINS(_filter->limit_mode,MASK(4)) )
	{
		result = CheckNetExposureLimit(charge_value);
	}

	//check max_order_qty limit
	if( (RMS_SUCCESS==result) && BIT_CONTAINS(_filter->limit_mode,MASK(5)) )
	{
		result = CheckMaxOrdQtyLimit();
	}

	//check max_order_val limit
	if( (RMS_SUCCESS==result) && BIT_CONTAINS(_filter->limit_mode,MASK(6)) )
	{
		result = CheckMaxOrdValLimit(charge_value);
	}


	return result;
}

/**
 * Check if the order is allowed to buy or sell based on the account filter settings.
 *
 * @param[in] buy_new If true, check if the order is allowed to buy new, otherwise, check if the order is allowed to sell.
 *
 * @return RMS_SUCCESS if the order is valid, otherwise, RMS error code.
 */
RMSErrCode AccountFilterHelper::AllowToBuySell(bool buy_new)
{
	RMSErrCode result = RMS_SUCCESS;
	
	switch(_order.side())
	{
	case SIDE_BUY:
		if(buy_new) 
		{
			if (!(BIT_CONTAINS(_filter->authorized_order_type, kAllowedToBuy) && 
				 !BIT_CONTAINS(_filter->authorized_order_type, MASK(23))))
			{
				result = RMSLogRetError(_error_msg, ONLY_BUY_IN_ALLOWED_FOR_ACC_FLT, 
					_filter->path, _filter->client_id, _filter->account);
			}
		}
		else
		{
			if (!BIT_CONTAINS(_filter->authorized_order_type, kAllowedToBuy))
			{
				result = RMSLogRetError(_error_msg, INVALID_ORD_SIDE_FOR_ACC_FLT, "Buy",
					_filter->path, _filter->client_id, _filter->account);
			}
		}
		break;
	case SIDE_SELL:
		if (!BIT_CONTAINS(_filter->authorized_order_type, kAllowedToSell))
		{
			result = RMSLogRetError(_error_msg, INVALID_ORD_SIDE_FOR_ACC_FLT, "Sell",
				_filter->path, _filter->client_id, _filter->account);
		}
		break;
	case SIDE_SHORT_SELL:
		if (!BIT_CONTAINS(_filter->authorized_order_type, kAllowedToShortSell))
		{
			result = RMSLogRetError(_error_msg, INVALID_ORD_SIDE_FOR_ACC_FLT, "Short Sell",
				_filter->path, _filter->client_id, _filter->account);
		}
		break;
	default:
		result = RMSLogRetError(_error_msg, INVALID_ORD_SIDE_FOR_ACC_FLT, "Undefined sided",
			_filter->path, _filter->client_id, _filter->account);
		break;
	}

	return result;
}

/**
 * @brief Check if the account filter's calc mode is satisfied.
 *
 * @param[in] margin_type The margin type of the product.
 * @param[in] im The current im value.
 * @param[in] prev_im The previous im value.
 * @param[in] cash The current cash value.
 * @param[in] prev_cash The previous cash value.
 *
 * @return RMS_SUCCESS if the calc mode is satisfied, RMS_ERROR otherwise.
 * 
 * 
 * Rahul + Feb 10, 2025 + Since we are calculating im for put option margin instrument contact, we need to consider the im value for margin_available_for_trading, similar to cash account.
 * Rahul + Feb 10, 2025 + Updated margin_available_for_trading formula.
 */
RMSErrCode AccountFilterHelper::CheckCalcMode(int margin_type, double im, double prev_im,double cash, double prev_cash, const char* product)
{
 	RMSErrCode result = RMS_SUCCESS;

	if(_filter->calc_mode == AccFlt::kCalcModeNone )
	{
		return result;
	}
	
	if(margin_type == InsFlt::kNonMarginProduct)
	{
		if( _filter->calc_mode == AccFlt::kCalcModeCashAccount )
		{
			// Collateral Haircuts bug fix
			//real8 margin_available_for_trading = _filter->account_value - _filter->collateral_haircut  + -abs(cash) + _filter->GetReadOnlyMarginRequirement();
			//real8 value = _filter->cash_balance + -abs(cash);
			// Below logic is commented based on HK BU requirement
			//if (_filter->transaction_not_booked>=0)
			//	value = (_filter->cash_balance - 2*_filter->transaction_not_booked)/*actual cash balance*/ + -abs(cash);
			//else
			//	value = _filter->cash_balance + -abs(cash);
			real8 margin_available_for_trading = _filter->account_value + _filter->GetReadOnlyMarginRequirement() + -abs(_filter->equity_order) - _filter->equity_position_value + -abs(cash-prev_cash)  ;
			if (!IS_NULL_OR_EMPTY(_filter->account))
				LOG_DEBUG(LOGGER, "CashAccount margin_available_for_trading:%f, account_value:%f, collateral_haircut:%f, margin_requirement:%f, cash_balance:%f, cash:%f, -abs(cash):%.2f, prev_cash:%.2f, equity_position_value:%.2f, open_equity_order:%0.2f.\n"
				, margin_available_for_trading, _filter->account_value, _filter->collateral_haircut, _filter->GetReadOnlyMarginRequirement(), _filter->cash_balance, cash, -abs(cash), prev_cash, _filter->equity_position_value, -abs(_filter->equity_order));
			//if( (value < 0  ||  margin_available_for_trading < 0) && (cash - prev_cash > 0) )
			if ((margin_available_for_trading < 0) && abs(cash) != 0 && (cash - prev_cash > 0))
			{
				result = RMSLogRetError(_error_msg, INSUFFICIENT_MARGIN_AVAILABLE, _filter->path , abs(cash),margin_available_for_trading);
				return result;
			}
		}
		else if( _filter->calc_mode == AccFlt::kCalcModeMarginAccount )
		{
			// Collateral Haircuts bug fix
			//real8 margin_available_for_trading = _filter->account_value - _filter->collateral_haircut  + -abs(im) + _filter->GetReadOnlyMarginRequirement();
			//real8 value = _filter->cash_balance - _filter->transaction_not_booked + -abs(im) - _filter->collateral_haircut;
			//  Below logic is commented based on HK BU requirement
			//if (_filter->transaction_not_booked>=0)
			//	value = (_filter->cash_balance - 2*_filter->transaction_not_booked)/*actual cash balance*/  - _filter->transaction_not_booked + -abs(im) - _filter->collateral_haircut;
			//else
			//	value = _filter->cash_balance - _filter->transaction_not_booked + -abs(im) - _filter->collateral_haircut;
			real8 margin_available_for_trading = _filter->account_value + _filter->GetReadOnlyMarginRequirement() + -abs(_filter->equity_order) - _filter->collateral_haircut + -abs(im-prev_im) ;
			if (!IS_NULL_OR_EMPTY(_filter->account))
				LOG_DEBUG(LOGGER, "margin_available_for_trading:%f, im:%f, prev_im:%f, cash:%f, prev_cash:%f,_filter->account_value:%f,MarginRequirement:%f, _filter->equity_order:%f, _filter->equity_position_value:%f,_filter->collateral_haircut:%f\n"
					, margin_available_for_trading, im, prev_im, cash, prev_cash, _filter->account_value, _filter->GetReadOnlyMarginRequirement(), _filter->equity_order, _filter->equity_position_value, _filter->collateral_haircut);
			//if( (value < 0  ||  margin_available_for_trading < 0) && (im-prev_im > 0))
			if ((margin_available_for_trading < 0) && abs(im) != 0 && (im - prev_im > 0))
			{
				result = RMSLogRetError(_error_msg, INSUFFICIENT_MARGIN_AVAILABLE, _filter->path , abs(im), margin_available_for_trading);
				return result;
			}
		}
	}
	else
	{
		if (ISOPTIONS(product))
		{
			// Collateral Haircuts bug fix
			//real8 margin_available_for_trading = _filter->account_value - _filter->collateral_haircut + -abs(im) + _filter->GetReadOnlyMarginRequirement();
			//real8 value = _filter->cash_balance + -abs(im);
			real8 margin_available_for_trading = _filter->account_value + _filter->GetReadOnlyMarginRequirement() + -abs(_filter->equity_order) - _filter->collateral_haircut + -abs(im-prev_im);
			if(!IS_NULL_OR_EMPTY(_filter->account))
				LOG_DEBUG(LOGGER, "margin_available_for_trading:%f, im:%f, prev_im:%f, cash:%f, prev_cash:%f,_filter->account_value:%f,MarginRequirement:%f, _filter->equity_order:%f, _filter->equity_position_value:%f,_filter->collateral_haircut:%f\n"
				, margin_available_for_trading, im, prev_im, cash, prev_cash, _filter->account_value, _filter->GetReadOnlyMarginRequirement(), _filter->equity_order, _filter->equity_position_value, _filter->collateral_haircut);
			//if ((value < 0 || margin_available_for_trading < 0) && (im - prev_im > 0))
			if ((margin_available_for_trading < 0) && abs(im) != 0 && (im - prev_im > 0))
			{
				result = RMSLogRetError(_error_msg, INSUFFICIENT_MARGIN_AVAILABLE, _filter->path, abs(im), margin_available_for_trading);
				return result;
			}
		}
		else
		{
			// Collateral Haircuts bug fix
			real8 margin_available_for_trading = _filter->account_value - _filter->collateral_haircut + _filter->equity_order + -abs(im);
			//LOG_DEBUG(LOGGER, "margin_available_for_trading:%f,_filter->account_value:%f, _filter->collateral_haircut:%f, _filter->equity_order:%f, im:%f,prev_im:%f\n", margin_available_for_trading, _filter->account_value, _filter->collateral_haircut, _filter->equity_order, im, prev_im);
			if ((margin_available_for_trading < 0) && (im - prev_im > 0))
			{
				result = RMSLogRetError(_error_msg, INSUFFICIENT_MARGIN_AVAILABLE_MARGIN, _filter->path, margin_available_for_trading);
				return result;
			}
		}
	}
	
	return result;
}

/**
 * @brief Check if the buy limit is exceeded.
 *
 * @param[in] charge_value The value of the order to be checked.
 *
 * @return RMS_SUCCESS if the value is within the limit, RMS_ERROR otherwise.
 */
bool AccountFilterHelper::CheckBuyLimit(real8 charge_value)
{
	//RMSErrCode result = RMS_SUCCESS;
	bool buylimit_ret = true;

	if ((_filter->buy_limit - _filter->buy_exposure) < charge_value)
	{
		//result = RMSLogRetError(_error_msg, VALUE_LIMIT_EXCEEDED_ACCT, 
			//"AccFlt Buy", charge_value, _filter->path);

		buylimit_ret = false;
	}

	//return result;
	return buylimit_ret;
}

/**
 * @brief Check if the sell limit is exceeded.
 *
 * @param[in] charge_value The value of the order to be checked.
 *
 * @return true if the value is within the limit, false otherwise.
 */
bool AccountFilterHelper::CheckSellLimit(real8 charge_value)
{
	//RMSErrCode result = RMS_SUCCESS;
	bool selllimit_ret = true;

	if ((_filter->sell_limit - _filter->sell_exposure) < charge_value)
	{
		//result = RMSLogRetError(_error_msg, VALUE_LIMIT_EXCEEDED_ACCT, 
			//"AccFlt Sell", charge_value, _filter->path);
		selllimit_ret = false;
	}

	//return result;
	return selllimit_ret;
}

/**
 * @brief Check if the margin load limit is exceeded.
 *
 * @return true if the value is within the limit, false otherwise.
 */
bool AccountFilterHelper::CheckMarginLoadLimit()
{
	//RMSErrCode result = RMS_SUCCESS;
	bool marginloan_result = true;

	if ((_filter->loan_limit + _filter->cash_balance /*+ -abs(_filter->buy_exposure) + -abs(_filter->sell_exposure)*/) < 0)
	{
		//result = RMSLogRetError(_error_msg, VALUE_LIMIT_EXCEEDED_ACCT, 
			//"Margin Load Limit", _filter->loan_limit + _filter->cash_balance, _filter->path);
		marginloan_result = false;
	}

	//return result;
	return marginloan_result;
}

//
RMSErrCode AccountFilterHelper::CheckNetLossLimit(double charge_value)
{
	RMSErrCode result = RMS_SUCCESS;

	if( _filter->net_loss_limit + _filter->getRealizedPL() < 0 )
	{
		//when check failed, Reject below order
		//net qty 0; buy order for long instrument;short sell order for short instrument
		if( (_filter->net_qty == 0 || (_filter->net_qty>0 && _order.side() == SIDE_BUY) || (_filter->net_qty<0 && _order.side() == SIDE_SHORT_SELL)) )
		{
			result = RMSLogRetError(_error_msg, VALUE_LIMIT_EXCEEDED_ACCT, 
				"Net Loss Limit", charge_value, _filter->path);
		}
	}

	return result;
}

//
RMSErrCode AccountFilterHelper::CheckNetExposureLimit(double charge_value)
{
	RMSErrCode result = RMS_SUCCESS;

	if( _filter->net_exposure_limit - _filter->net_exposure < 0 )
	{
		//when check failed, Reject below order
		//net qty 0; buy order for long instrument;short sell order for short instrument
		if( (_filter->net_qty == 0 || (_filter->net_qty>0 && _order.side() == SIDE_BUY) || (_filter->net_qty<0 && _order.side() == SIDE_SHORT_SELL)) )
		{
			result = RMSLogRetError(_error_msg, VALUE_LIMIT_EXCEEDED_ACCT, 
					"Net Exposure Limit", charge_value, _filter->path);
		}
	}

	return result;
}

RMSErrCode AccountFilterHelper::CheckMaxOrdQtyLimit()
{
	RMSErrCode result = RMS_SUCCESS;

	if( _filter->max_ord_qty < _order.orderqty())
	{
		result = RMSLogRetError(_error_msg, QTY_LIMIT_EXCEEDED, 
			_order.orderqty(), "AccountFilter max order"/*, acc_flt.max_order_qty*/);
	}
	return result;
	
}

RMSErrCode AccountFilterHelper::CheckMaxOrdValLimit(double charge_value)
{
	RMSErrCode result = RMS_SUCCESS;
	
	if( _filter->max_ord_val < charge_value)
	{
		result = RMSLogRetError(_error_msg, VALUE_LIMIT_EXCEEDED, 
			"AccountFilter max order", charge_value/*, acct_flt.max_order_value*/);
	}
	return result;
}
