#include "execution_report_0_handler.h"
#include "trade_calculation.h"
#include "rms_imdb_mgr.h"
#include "ord_formula.h"
#include "rms_mgr_ref.h"

/**
 * Initialize the Order object with the values from report.
 * This function is similar to that in NewOrderSingleHandler,
 * but it does not copy the optional fields.
 * 
 * Rahul + 16 Jan, 2025 + If underlying is not present in the report, then it is set to the instrument.
 *			Bug fix: Underlying was not being set in the order object & to avoid position IsValid() failure for non option product.
 */
bool ExecutionReport_0_Handler::InitializeNewOrder(Order &order, DBVisit &db_visit)
{
	try
	{
		order.order_id = report.orderid().c_str();
		order.client_id = report.clientid().c_str();
		order.trading_acct = report.account().c_str();
		order.exchange = report.exchange().c_str();
		order.product = report.product().c_str();
		order.instrument = report.instrument().c_str();
		order.side = boost::lexical_cast<int4>(report.side());
		order.order_type = boost::lexical_cast<int4>(report.ordertype());
		order.order_qty = boost::lexical_cast<real8>(report.orderqty());
		order.order_price = data.order_price;
		OPTIONAL_COPY_M2DB(order, report, time_inforce, timeinforce, false);
		OPTIONAL_COPY_STRING_M2DB(order, report, expire_date, expiredate, false);
		order.exec_qty = 0;
		order.exec_price = 0;
		order.order_time = report.ordertime().c_str();
		if (!IS_NULL_OR_EMPTY(data.underlying))
			order.underlying = data.underlying;
		else
			order.underlying = report.instrument().c_str();
		if (ISOPTIONS(report.product().c_str()))
		{
			order.open_close = data.open_close;
			order.put_or_call = data.put_or_call;
			order.contract_size = data.contract_size;
			LOG_DEBUG(LOGGER,"open_close:%c,put_or_call:%c,Underlying:%s\n", order.open_close, order.put_or_call, order.underlying);
		}
		order.UpdateHashKeys();
	}
	catch (...)
	{
		return false;
	}
	return true;
}

/**
 * Validate the ExecutionReport message. This function first calls the base class
 * version to check for some common fields. Then it checks if the OrderType field
 * is present.
 *
 * @return true if the validation is successful, otherwise false.
 */
bool ExecutionReport_0_Handler::ValidateReport()
{
	if (!ExecutionReport_Handler::ValidateReport())
	{
		return false;
	}

	if (!report.has_ordertype())
	{
		result = RMSLogRetError(error_msg, MSG_FIELD_MISSING, "OrderType");
		return false;
	}

	return true;
}

/**
 * Load the current order from the database. The order id is checked later in Run().
 * 
 * @param db_visit The database visit object.
 * @return true if the loading is successful, otherwise false.
 */
bool ExecutionReport_0_Handler::LoadOrder(DBVisit &db_visit)
{
	// Order id will be checked later in Run().
	db_visit.LoadCurOrder(report.orderid().c_str());
	return true;
}

/**
 * Update the order value based on the order type. For market order types, it uses
 * the instrument's reference price. For limit order types, it uses the limit price
 * given in the report.
 *
 * @param db_visit The database visit object.
 * @return true if the update is successful, otherwise false.
 */
bool ExecutionReport_0_Handler::UpdateOrderValue(DBVisit &db_visit)
{
	AccountFilter *acc_flt = db_visit.GetLeafAccFlt();
	Instrument *ins = db_visit.GetIns();	// not null.

	if (ORDER_TYPE_IS_MKT_CLASS(report.ordertype()))
	{
		// The following order type uses market order.
		real8 ref_px = ins->GetRefPrice();
		if (ref_px > 0)
		{
			data.order_price = ref_px;
		}
		else
		{
			result = RMSLogRetError(error_msg, INVALID_MARKET_PRICE, ref_px, "Execution Report",
				report.orderid().c_str(), report.clientid().c_str(), report.account().c_str(),
				report.product().c_str(), report.exchange().c_str(), report.instrument().c_str());
			return false;
		}
	}
	else
	{
		if (report.has_price())
		{
			if (report.price() > 0)
			{
				data.order_price = report.price();
			}
			else
			{
				result = RMSLogRetError(error_msg, INVALID_LIMIT_PRICE, report.price(), "Execution Report",
					report.orderid().c_str(), report.clientid().c_str(), report.account().c_str(),
					report.product().c_str(), report.exchange().c_str(), report.instrument().c_str());
				return false;
			}
		}
		else
		{
			result = RMSLogRetError(error_msg, MSG_FIELD_MISSING, "Price");
			return false;
		}
	}

	// The order value & price are using the instrument currency.
	data.order_value = report.orderqty() * data.order_price * ins->contract_size;
	STRCPY(const_cast<char *>(report.instrument().c_str()), ins->instrument);

	return true;
}

/**
 * Validate the current order in the database. If the current order exists, it compares the id, client id, account, product, exchange, instrument, side, order type, order qty, and price fields.
 * If the comparison is not successful, it returns false. If the comparison is successful, it returns true without modifying anything in the database.
 * If the current order does not exist, it simply returns true.
 *
 * @param db_visit The database visit object.
 * @return true if the validation is successful, otherwise false.
 */
bool ExecutionReport_0_Handler::ValidateCurOrder(DBVisit &db_visit)
{
	if (db_visit.GetCurOrder() != NULL)
	{
		if (!ExecutionReport_Handler::ValidateCurOrder(db_visit))
		{
			return false;
		}
		// The new order is considered to be sent twice. In this case, just send out the execution_report, without
		// modifying anything in the db.
		result = RMS_SUCCESS;
		return true;
	}

	return true;
}

/**
 * Process the current order in the database.
 * If the current order does not exist, it creates a new order in the database.
 * If the current order exists, it does nothing.
 * It does not perform any business checking for ExecutionReport(0).
 * !
 * @param db_visit The database visit object.
 * @return true if the processing is successful, otherwise false.
 */
bool ExecutionReport_0_Handler::ProcessCurOrder(DBVisit &db_visit)
{
	// Below is normal order checking flow.
	if (db_visit.GetCurOrder() == NULL)
	{

		Order order_rcd;		// If checking is successful, this struct will be inserted into db.
		if (!InitializeNewOrder(order_rcd, db_visit))	// Calculated.
		{
			result = RMSLogRetError(error_msg, ORD_CREATION_FAILURE, report.orderid().c_str());
			return false;
		}

		if (!db_visit.CreateOrder(order_rcd))
		{
			result = RMSLogRetError(error_msg, ORD_CREATION_FAILURE, report.orderid().c_str());
			return false;
		}

		// No business checking for ExecutionReport(0).
		// !
		TradeCalculation::Run(db_visit, NULL, NULL);
	}
	return result == RMS_SUCCESS;
}

// ----------------------------------------------------------------------------------------------------------------------------------