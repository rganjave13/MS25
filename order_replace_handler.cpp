#include "order_replace_handler.h"
#include "msg_header_express.h"
#include "trade_calculation.h"
#include "formula.h"
#include "rms_mgr_ref.h"
#include "instrument_filter_helper.h"
#include "account_filter_helper.h"
#include "underlying_filter_helper.h"

using namespace mercury::net::messages;

/**
 * \brief Try to parse the given OrderReplace message.
 *
 * \param param a BuffRecvParam object which contains the received message.
 *
 * \return true if the parsing is successful, false otherwise.
 */
bool OrderReplaceHandler::ParseMsg(const BuffRecvParam &param)
{
	if (param.buff == NULL || param.header.msgtype != MSG_TYPE_ORDER_REPLACE)
	{
		return false;
	}

	if (!order.ParseFromArray(param.buff, param.length))
	{
		result = RMSLogRetError(error_msg, MSG_PARSING_FAILURE, param.header.seq, param.header.msgtype,
			param.header.sender, param.header.onbehalfof);
		return false;
	}

	LOG_TRANS(LOGGER, "%s Received OrderReplace %s<%s, %s, %s, %s, %s, %f, %f, %s>.\n",
		MsgHeaderExpress(param.header).c_str(), order.orderid().c_str(), order.clientid().c_str(),
		order.account().c_str(), order.product().c_str(),
		order.exchange().c_str(), order.instrument().c_str(), order.orderqty(), order.price(), order.symbolsfx().c_str());

	return true;
}

/**
 * \brief Prepare the database visit object before processing the OrderReplace.
 * This function validates the OrderReplace message and initializes the
 * database visit object. If any of the above steps fails, it returns false and
 * sets the result code.
 *
 * \param db_visit a DBVisit object to store the database visit information.
 *
 * \return true if the preparation is successful, false otherwise.
 */
bool OrderReplaceHandler::Prepare(DBVisit &db_visit)
{
	if (!order.has_clientid())
	{
		result = RMSLogRetError(error_msg, MSG_FIELD_MISSING, "Client ID");
		return false;
	}

	if (!order.has_account())
	{
		result = RMSLogRetError(error_msg, MSG_FIELD_MISSING, "Account");
		return false;
	}

	if (!order.has_ordertime())
	{
		result = RMSLogRetError(error_msg, MSG_FIELD_MISSING, "OrderTime");
		return false;
	}

	if (!db_visit.Init(
		order.clientid().c_str(),
		order.account().c_str(),
		order.product().c_str(),
		order.exchange().c_str(),
		order.instrument().c_str(),
		order.symbolsfx().c_str()))
	{
		result = RMSLogRetError(error_msg, ARCHIVE_NOT_FOUND, "Order Replace",
			order.orderid().c_str(), order.clientid().c_str(), order.account().c_str(),
			order.product().c_str(), order.exchange().c_str(), order.instrument().c_str());
		return false;
	}

	if (db_visit.LoadCurOrder(order.orderid().c_str()) == NULL)
	{
		result = RMSLogRetError(error_msg, ORD_NOT_FOUND,
			order.orderid().c_str(), order.clientid().c_str(), order.account().c_str(),
			order.product().c_str(), order.exchange().c_str(), order.instrument().c_str());
		return false;
	}

	return true;
}

/**
 * @brief Generate the intermediate data of an Order Replace.
 * @param db_visit The database visit object.
 * @return true if the generation is successful, otherwise false.
 * @details This function generates the intermediate data of an Order Replace.
 * 		It first checks if the order type is market order type.
 * 		If it is, it uses the instrument reference price.
 * 		If it is not, it uses the limit price given in the order.
 * 		It then calculates the order value based on the order qty, order price, and contract size.
 * 		It also calculates the order value delta based on the old order quantity and price.
 * 		Finally, it returns true if all the above operations are successful, otherwise false.
 * 
 * Rahul + 16 Jan, 2025 + If underlying is not present in the report, then it is set to the instrument.
 *			Bug fix: Underlying was not being set in the order object & to avoid position IsValid() failure for non option product.
 */
bool OrderReplaceHandler::GenerateIntermediateData(DBVisit &db_visit)
{
	Instrument *ins = db_visit.GetIns();

	real8 pre_order_price = db_visit.GetCurOrder()->order_price;

	if (ORDER_TYPE_IS_MKT_CLASS(order.ordertype()))
	{
		// The following order type uses market order.
		if (order.has_price() && order.price() > 0)
		{
			data.order_price = order.price();
		}
		else
		{
			real8 ref_px = ins->GetRefPrice();
			if (ref_px > 0)
			{
				data.order_price = ref_px;
			}
			else
			{
				result = RMSLogRetError(error_msg, INVALID_MARKET_PRICE, ref_px, "Order Replace",
					order.orderid().c_str(), order.clientid().c_str(), order.account().c_str(),
					order.product().c_str(), order.exchange().c_str(), order.instrument().c_str());
				return false;
			}
		}
	}
	else
	{
		if (order.has_price())
		{
			if (order.price() > 0)
			{
				data.order_price = order.price();
			}
			else
			{
				result = RMSLogRetError(error_msg, INVALID_LIMIT_PRICE, order.price(), "Order Replace",
					order.orderid().c_str(), order.clientid().c_str(), order.account().c_str(),
					order.product().c_str(), order.exchange().c_str(), order.instrument().c_str());
				return false;
			}
		}
		else
		{
			result = RMSLogRetError(error_msg, MSG_FIELD_MISSING, "Price");
			return false;
		}
	}

	data.order_value = order.orderqty() * data.order_price * ins->contract_size;
	data.order_value_delta = data.order_value - (order.prevorderqty() * pre_order_price * ins->contract_size);
	STRCPY(const_cast<char *>(order.instrument().c_str()), ins->instrument);
	if (!IS_NULL_OR_EMPTY(ins->underlying))
		data.underlying = ins->underlying;
	else
		data.underlying = ins->instrument;
	if (ISOPTIONS_GET_UDRLY(order.product().c_str(), data.underlying_product))
	{
		data.put_or_call = ins->put_or_call;
		data.contract_size = ins->contract_size;
	}
	return true;
}

/**
 * @brief Runs the order replace handler.
 * @param db_visit The database visit object.
 * @return true if the order replace is successfully handled, otherwise false.
 * @details This function first checks if the order is in conflict with the existing orders in the database.
 *          If the order is in conflict with the existing orders in the database, it logs an error message and returns false.
 *          If the order is not in conflict with the existing orders in the database, it then does the normal order checking flow, which
 *          includes checking the instrument level, checking the account level, and checking the dealer approval if
 *          necessary. If all the checks are successful, it creates a new order in the database and sends out the
 *          execution report. If any of the checks fail, it returns false and logs an error message.
 */
bool OrderReplaceHandler::Run(DBVisit &db_visit)
{
	if (!MsgRcdComparer::CompareOrderFeature(*db_visit.GetCurOrder(), order))
	{
		result = RMSLogRetError(error_msg, ORD_ID_CONFLICT, order.orderid().c_str());
		return false;
	}

	Order *ord = db_visit.GetCurOrder();
	Order new_ord = *ord;
	if (!InitializeNewOrder(new_ord, db_visit))
	{
		result = RMSLogRetError(error_msg, ORD_CREATION_FAILURE, order.orderid().c_str());
		return false;
	}

	AccountFilter *leaf_acc = db_visit.GetLeafAccFlt();
	if (leaf_acc->action_mode == AccountFilter::kActionModeAcceptAll)
	{
		result = RMS_SUCCESS;
	}
	else if (leaf_acc->action_mode == AccountFilter::kActionModeDealerApproval)
	{
		result = RMS_DEALER_APPROVAL_REQUESTED;
	}
	else if (order.has_dealeraction() && order.dealeraction() == DEALER_ACTION_APPROVED)
	{
		result = RMS_SUCCESS;
	}
	else
	{
		if (ISOPTIONS(order.product().c_str()))
		{
			result = OptionConversion< OrderReplace>(order,data);
			LOG_DEBUG(LOGGER, "open_close:%c\n", data.open_close);
			if (result != RMS_SUCCESS)
				return false;
			data.buy_new = true;// should not bypass limit checking
			//assign new value to new_ord.
			new_ord.open_close = data.open_close;
			if (CheckUnderlyingLevel(db_visit) != RMS_SUCCESS)
				return false;
		}
		else
		{
			UpdateShortSellOrNewBuy();
		}		
		if ((result = CheckInstrumentLevel(db_visit)) != RMS_SUCCESS)
			return false;
		result = CheckAccountLevel(new_ord, db_visit);
		if (result != RMS_SUCCESS && result != RMS_DEALER_APPROVAL_REQUESTED)
			return false;
	}

	if (result == RMS_SUCCESS)
	{
		// Copy back to order.
		Order old_ord = *ord;
		*ord = new_ord;
		db_visit.UpdateCurOrder();

		// Calculate account & instrument.
		TradeCalculation::Run(db_visit, &old_ord, NULL);
	}

	GenerateAndSendExecutionReport();

	return result == RMS_SUCCESS;
}

/**
 * @brief Handle order replace failure.
 * @param db_visit The database visit object.
 * @details This function sends an OrderCancelReject to the client if the order replace fails.
 * 		It first generates the OrderCancelReject message.
 * 		If the generation is successful, it sends the message to the client.
 * 		If the sending is successful, it logs the message in the transaction log.
 * 		If the sending fails, it logs the error message in the transaction log.
 */
void OrderReplaceHandler::OnFailed(DBVisit &db_visit)
{
	OrderCancelReject order_cancel_reject;
	const MSG_TYPE msg_type = MSG_TYPE_ORDER_CANCEL_REJECT;
	if (GenerateOrderCancelReject(order_cancel_reject))
	{
		SessionManager::return_codes send_rc = SSMGR->AsyncSend(
			msg_type,
			MessageHeader::kTransaction | MessageHeader::kResentEnabled,
			&order_cancel_reject,
			header.sender);
		if (send_rc == SessionManager::kSuccess)
		{
			LOG_TRANS(LOGGER, "%s Sending OrderCancelReject %s(%s).\n", MsgHeaderExpress(header, 0, msg_type).c_str(),
				order_cancel_reject.orderid().c_str(), order_cancel_reject.text().c_str());
		}
		else
		{
			RMSLogRetError(error_msg, MSG_SENDING_FAILURE, "OrderCancelReject", header.sender,
				SessionManager::GetReturnCodeString(send_rc));
		}
	}
}


/**
 * @brief Check if the order is buy new or short sell, if so, update the side field of the order.
 *
 * If the order is sell, check if it is sell or short sell, if short sell, change the field value.
 * If the order is buy, check if it is buy new, if so, set the buy new flag to true.
 */
void OrderReplaceHandler::UpdateShortSellOrNewBuy()
{
	// If the order is sell, check if it is sell or short sell, if short sell, change the field value.
	OrderInfoImpl<OrderReplace> temp(order);
	real8 total_abs_qty = PosFormula::GetPositionTotalAbsQty(temp);

	if (order.side() == SIDE_SELL)
	{
		if (total_abs_qty < order.orderqty() - order.prevorderqty()) // short sell.
		{
			order.set_side(SIDE_SHORT_SELL);
		}
	}
	else if (order.side() == SIDE_BUY)
	{
		if (total_abs_qty + order.orderqty() - order.prevorderqty() > 0)
		{
			data.buy_new = true;
		}
	}
}

/**
 * \brief Check if the order is valid according to the underlying filter settings.
 *
 * This function checks if the order can pass the underlying filter settings. The order type/ side /price range check is against the leaf level only.
 * (meaning underlying filter setting at account level overwrite the others). The various limit check is bottom up, need to check again each limit from leaf to root.
 *
 * \param db_visit The DBVisit object.
 *
 * \return RMS_SUCCESS if the order is valid, otherwise, RMS error code.
 *
 * Rahul + feb 10, 2025 + Added change for liquidate order, strictly do account level limit check for option order/s, not done at underlyingfilter level.
 */
RMSErrCode OrderReplaceHandler::CheckUnderlyingLevel(DBVisit& db_visit)
{
	result = RMS_SUCCESS;

#ifdef RMS_PERF_TEST
	LOG_INFO(LOGGER, "Checking Underlying Level: %.2f .\n", RMS_TIMER->GetTime());
#endif
	OrderInfoImpl<OrderReplace> temp(order);

	if ((result = db_visit.GetCAList().CheckUnderlyingFilterFromLeafToRoot(temp, data.order_value, data.buy_new, data.underlying, data.symbol, data.open_close, error_msg)) == RMS_SUCCESS &&
		(result = db_visit.GetDealerCAList().CheckUnderlyingFilterFromLeafToRoot(temp, data.order_value, data.buy_new, data.underlying, data.symbol, data.open_close, error_msg)) == RMS_SUCCESS)
	{
		return result;
	}
	return result;
}

/**
 * @brief Check if the order is valid according to the instrument filter settings.
 *
 * This function checks if the order can pass the instrument filter settings. The order type/ side /price range check is against the leaf level only.
 * (meaning instrument filter setting at account level overwrite the others). The various limit check is bottom up, need to check again each limit from leaf to root.
 *
 * @param db_visit The DBVisit object.
 *
 * @return RMS_SUCCESS if the order is valid, otherwise, RMS error code.
 * 
 * Rahul + feb 10, 2025 + Added change for liquidate order, strictly do account level limit check for option order/s, not done at instrumentfilter level.
 */
RMSErrCode OrderReplaceHandler::CheckInstrumentLevel(DBVisit &db_visit)
{
	result = RMS_SUCCESS;

	OrderInfoImpl<OrderReplace> temp(order);
	InstrumentFilterHelper leaf_flt(db_visit.GetLeafInsFlt(), temp, error_msg);

	// Buy/sell check
	if ((result = leaf_flt.ValidateOrder(data.buy_new, data.open_close)) == RMS_SUCCESS)
	{
		//New logic added, return success if it is liquidate order
		if (isLiquidateOrder())
		{
			LOG_INFO(LOGGER, "<%s> Liquidate order, bypass following limit check.\n", order.orderid().c_str());
			return RMS_SUCCESS;
		}

		if ((result = leaf_flt.CheckOrderRange(data.order_value, db_visit.GetIns()->GetRefPrice())) == RMS_SUCCESS &&
			(result = db_visit.GetCAList().CheckInstrumentFilterFromLeafToRoot(temp, data.order_value_delta, data.buy_new, data.open_close, error_msg)) == RMS_SUCCESS)
		{
			result = db_visit.GetDealerCAList().CheckInstrumentFilterFromLeafToRoot(temp, data.order_value_delta, data.buy_new, data.open_close, error_msg);
		}
	}

	return result;
}

/**
 * @brief Check if the order is valid according to the account filter settings.
 *
 * This function checks if the order can pass the account filter settings. The order type/ side check is against the setting on this account only.
 * The limit/margin checking is bottom up, check against all settings from leaf to root.
 *
 * @param[in] new_ord_rcd The new order record.
 * @param[in] db_visit The DBVisit object.
 *
 * @return RMS_SUCCESS if the order is valid, otherwise, RMS error code.
 * 
 * Rahul + feb 10, 2025 + Added change for liquidate order, strictly do account level limit check for option order/s.
 */
RMSErrCode OrderReplaceHandler::CheckAccountLevel(Order &new_ord_rcd, DBVisit &db_visit)
{
	result = RMS_SUCCESS;

	OrderInfoImpl<OrderReplace> temp(order);
	AccountFilterHelper leaf_flt(db_visit.GetLeafAccFlt(), temp, error_msg);

	// Buy/sell check
	if ((result = leaf_flt.ValidateOrder(data.buy_new)) == RMS_SUCCESS)
	{
        if (ISOPTIONS(order.product().c_str()))
        {
			// AllowOptionOrderType(_order.side(),open_close,put_or_call,auth_order_type);
			result = OptionValidation(db_visit, order, data);
			if (result != RMS_SUCCESS)
				return result;
        }
        else if (isLiquidateOrder())
        {
			LOG_INFO(LOGGER, "<%s,%s> Liquidate order, bypass following limit check.\n", order.orderid().c_str(),order.product().c_str());
			return RMS_SUCCESS;
        }

		// Get current cash & im of orders under <Acc, Ins>.
		CashImData cash_im = GetIMAndCashChangeOfAccIns(db_visit, new_ord_rcd);
		InstrumentFilter *leaf_ins = db_visit.GetLeafInsFlt();

		if ((result = db_visit.GetCAList().CheckAccountFilterFromLeafToRoot(*leaf_ins, temp, cash_im, data.order_value_delta, error_msg)) == RMS_SUCCESS)
		{
			result = db_visit.GetDealerCAList().CheckAccountFilterFromLeafToRoot(*leaf_ins, temp, cash_im, data.order_value_delta, error_msg);
		}
	}

	return result;
}

/**
 * @brief Generate and send an execution report.
 *
 * This function generates an execution report based on the current order and the result of the order processing.
 * The execution report is then sent to the client.
 *
 * @note The execution report is sent regardless of whether the order is accepted or rejected.
 */
void OrderReplaceHandler::GenerateAndSendExecutionReport()
{
	ExecutionReport report;

	report.set_clordid(order.clordid());
	OPTIONAL_COPY_M2M(report, order, origclordid, false);
	OPTIONAL_COPY_M2M(report, order, orderid, false);
	OPTIONAL_COPY_M2M(report, order, clientid, false);
	OPTIONAL_COPY_M2M(report, order, account, false);
	report.set_execid("");
	report.set_exectranstype(EXEC_TRANS_TYPE_NEW);
	report.set_exchange(order.exchange());
	report.set_instrument(order.instrument().c_str());
	report.set_product(order.product());
	report.set_ordstatus(STATUS_PENDING_REPLACE);
	report.set_exectype(STATUS_PENDING_REPLACE);
	if (result == RMS_DEALER_APPROVAL_REQUESTED) report.set_dealeraction(DEALER_ACTION_PENDING_APPROVAL);
	report.set_orderqty(order.orderqty());
	report.clear_showqty();
	if (ORDER_TYPE_IS_MKT_CLASS(order.ordertype()))
	{
		report.set_price(data.order_price);
	}
	else
	{
		OPTIONAL_COPY_M2M(report, order, price, false);
	}
	report.set_ordertype(order.ordertype());
	report.set_side(order.side());
	report.clear_currency();
	report.clear_settlcurrency();
	report.clear_timeinforce();
	report.clear_expiredate();
	// TODO: set value to below fields.
	// {
	//report.set_lastshares(0);
	//report.set_lastprice(0);
	report.set_leavesqty(0);
	report.set_cumqty(0);
	report.set_avgprice(0);
	// }
	report.set_transacttime(order.transacttime());

	SendExecutionReport(report);
}

/**
 * @brief Generate an order cancel reject message.
 *
 * This function generates an order cancel reject message based on the current order and the result of the order processing.
 * The order cancel reject message is then sent to the client.
 *
 * @param order_cancel_reject The order cancel reject message to be populated.
 *
 * @return true if the message is populated successfully, false otherwise.
 */
bool OrderReplaceHandler::GenerateOrderCancelReject(OrderCancelReject &order_cancel_reject)
{
	OPTIONAL_COPY_M2M(order_cancel_reject, order, clordid, false);
	order_cancel_reject.set_orderid(order.orderid());
	OPTIONAL_COPY_M2M(order_cancel_reject, order, clientid, false);
	OPTIONAL_COPY_M2M(order_cancel_reject, order, account, false);
	OPTIONAL_COPY_M2M(order_cancel_reject, order, product, false);
	OPTIONAL_COPY_M2M(order_cancel_reject, order, exchange, false);
	order_cancel_reject.set_instrument(order.instrument().c_str());
	OPTIONAL_COPY_M2M(order_cancel_reject, order, origclordid, false);
	order_cancel_reject.set_ordstatus(STATUS_PENDING_REPLACE);
	order_cancel_reject.set_cxlrejresponseto(CXLRJT_TO_ORDER_REPLACE);
	order_cancel_reject.set_cxlrejreason(result);
	order_cancel_reject.set_text(error_msg);

	return true;
}

/**
 * @brief Initialize the Order object with the values from order replace request.
 * This function copies the values from the order replace request to the Order object.
 *
 * @param[in,out] ord_rcd The Order object to be initialized.
 * @param[in] db_visit The DBVisit object.
 *
 * @return true if the Order object is successfully initialized, false otherwise.
 * 
 * Rahul + 16 Jan, 2025 + If underlying is not present in the report, then it is set to the instrument.
 *			Bug fix: Underlying was not being set in the order object & to avoid position IsValid() failure for non option product.
 */
bool OrderReplaceHandler::InitializeNewOrder(Order &ord_rcd, DBVisit &db_visit)
{
	try
	{
		ord_rcd.side = boost::lexical_cast<int4>(order.side());
		ord_rcd.order_type = boost::lexical_cast<int4>(order.ordertype());
		ord_rcd.order_qty = boost::lexical_cast<real8>(order.orderqty());
		ord_rcd.order_price = data.order_price;
		if(!IS_NULL_OR_EMPTY(data.underlying))
			ord_rcd.underlying = data.underlying;
		else
			ord_rcd.underlying = order.instrument().c_str();
		if (ISOPTIONS(order.product().c_str()))
		{
			ord_rcd.open_close = data.open_close;
			ord_rcd.put_or_call = data.put_or_call;
			ord_rcd.contract_size = data.contract_size;
		}
	}
	catch (...)
	{
		return false;
	}
	return true;
}

/**
 * @brief Check if the order is a liquidate order (sell or buy new).
 *
 * The result is determined by the side and buy_new flag of the order.
 * If the side is sell, return true.
 * If the side is buy and buy_new is false, return true.
 * Otherwise, return false.
 */
//
bool OrderReplaceHandler::isLiquidateOrder()
{
	//buy_new and short sell was already initilized inside UpdateShortSellOrNewBuy
	if ((order.side() == SIDE_BUY && !data.buy_new) || order.side() == SIDE_SELL)
		return true;

	return false;
}