#include "new_order_single_handler.h"
#include "new_order_single.pb.h"
#include "msg_header_express.h"
#include "msg_rcd_comparer.h"
#include "trade_calculation.h"
#include "formula.h"
#include "rms_mgr_ref.h"
#include "instrument_filter_helper.h"
#include "account_filter_helper.h"
#include "underlying_filter_helper.h"

using namespace mercury::net::messages;

/**
 * \brief Try to parse the given NewOrderSingle message.
 *
 * \param param a BuffRecvParam object which contains the received message.
 *
 * \return true if the parsing is successful, false otherwise.
 */
bool NewOrderSingleHandler::ParseMsg(const BuffRecvParam &param)
{
	if (param.buff == NULL || param.header.msgtype != MSG_TYPE_NEW_ORDER_SINGLE)
	{
		return false;
	}

	if (!order.ParseFromArray(param.buff, param.length))
	{
		result = RMSLogRetError(error_msg, MSG_PARSING_FAILURE, param.header.seq, param.header.msgtype,
			param.header.sender, param.header.onbehalfof);
		return false;
	}

	LOG_TRANS(LOGGER, "%s Received NewOrderSingle %s<%s, %s, %s, %s, %s, %f, %f, %c, %c, %s, %c>.\n",
		MsgHeaderExpress(param.header).c_str(), order.order().orderid().c_str(), order.order().clientid().c_str(),
		order.order().account().c_str(), order.order().product().c_str(),
		order.order().exchange().c_str(), order.order().instrument().c_str(),
		order.order().orderqty(), order.order().price(), order.order().ordertype(), order.order().side(), order.order().symbolsfx().c_str(), order.order().openclose());

	return true;
}

/**
 * \brief Validate the NewOrderSingle message and initialize the database visit object.
 *
 * This function first validates the NewOrderSingle message. It checks if the
 * message contains the required fields: client id, account, order time, expire
 * date, trading session id, time in force, and order type. If any of these
 * fields is missing, it returns false and sets the result code.
 *
 * If the validation is successful, it initializes the database visit object.
 * If the initialization fails, it returns false and sets the result code.
 *
 * \param db_visit a DBVisit object to store the database visit information.
 *
 * \return true if the preparation is successful, false otherwise.
 */
bool NewOrderSingleHandler::Prepare(DBVisit &db_visit)
{
	if (!order.order().has_clientid())
	{
		result = RMSLogRetError(error_msg, MSG_FIELD_MISSING, "Client ID");
		return false;
	}

	if (!order.order().has_account())
	{
		result = RMSLogRetError(error_msg, MSG_FIELD_MISSING, "Account");
		return false;
	}

	if (!order.order().has_ordertime())
	{
		result = RMSLogRetError(error_msg, MSG_FIELD_MISSING, "OrderTime");
		return false;
	}

	if (!order.order().has_expiredate())
	{
		result = RMSLogRetError(error_msg, MSG_FIELD_MISSING, "ExpireDate");
		return false;
	}

	if (!order.order().has_tradingsessionid())
	{
		result = RMSLogRetError(error_msg, MSG_FIELD_MISSING, "TradingSessionID");
		return false;
	}

	if (!order.order().has_timeinforce())
	{
		result = RMSLogRetError(error_msg, MSG_FIELD_MISSING, "TimeInForce");
		return false;
	}
	//wrong check here, should not use order type and timeinforce to do valid check; additionally the check already
	//done in OMS, no need do it here again.
	/*else if(!Utilities::AllowTimeInforce(order.order().timeinforce(), order.order().ordertype()))
	{
		result = RMSLogRetError(error_msg, INVALID_TIME_INFORCE_FOR_INS_FLT, (char)order.order().timeinforce(),
			order.order().product(), order.order().exchange(), order.order().instrument());
		return false;
	}*/

	if (!db_visit.Init(
		order.order().clientid().c_str(),
		order.order().account().c_str(),
		order.order().product().c_str(),
		order.order().exchange().c_str(),
		order.order().instrument().c_str(),
		order.order().symbolsfx().c_str()))
	{
		result = RMSLogRetError(error_msg, ARCHIVE_NOT_FOUND, "New Order",
			order.order().orderid().c_str(), order.order().clientid().c_str(), order.order().account().c_str(),
			order.order().product().c_str(), order.order().exchange().c_str(), order.order().instrument().c_str());
		return false;
	}

	// Order id will be checked later in Run().
	db_visit.LoadCurOrder(order.order().orderid().c_str());

	return true;
}

/**
 * @brief Generate the intermediate data of a new order single.
 * @param db_visit The database visit object.
 * @return true if the generation is successful, otherwise false.
 * @details This function generates the intermediate data of a new order single.
 * 		It first checks if the order type is market order type.
 * 		If it is, it uses the instrument reference price.
 * 		If it is not, it uses the limit price given in the order.
 * 		It then calculates the order value based on the order qty, order price, and contract size.
 * 		Finally, it returns true if all the above operations are successful, otherwise false.
 * 
 * Rahul + 16 Jan, 2025 + If underlying is not present in the report, then it is set to the instrument.
 *			Bug fix: Underlying was not being set in the order object & to avoid position IsValid() failure for non option product.
 */
bool NewOrderSingleHandler::GenerateIntermediateData(DBVisit &db_visit)
{
	AccountFilter *acc_flt = db_visit.GetLeafAccFlt();
	Instrument *ins = db_visit.GetIns();	// not null.

	if (ORDER_TYPE_IS_MKT_CLASS(order.order().ordertype()))
	{
		if (order.order().has_price() && order.order().price() > 0)
		{
			data.order_price = order.order().price();
		}
		else
		{
			// The following order type uses market order.
			real8 ref_px = ins->GetRefPrice();
			if (ref_px > 0)
			{
				data.order_price = ref_px;
			}
			else
			{
				result = RMSLogRetError(error_msg, INVALID_MARKET_PRICE, ref_px, "New Order",
					order.order().orderid().c_str(), order.order().clientid().c_str(), order.order().account().c_str(),
					order.order().product().c_str(), order.order().exchange().c_str(), order.order().instrument().c_str());
				return false;
			}
		}
	}
	else
	{
		if (order.order().has_price())
		{
			if (order.order().price() > 0)
			{
				data.order_price = order.order().price();
			}
			else
			{
				result = RMSLogRetError(error_msg, INVALID_LIMIT_PRICE, order.order().price(), "New Order",
					order.order().orderid().c_str(), order.order().clientid().c_str(), order.order().account().c_str(),
					order.order().product().c_str(), order.order().exchange().c_str(), order.order().instrument().c_str());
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
	data.order_value = order.order().orderqty() * data.order_price * ins->contract_size;

#ifdef RMS_PERF_TEST
	LOG_INFO(LOGGER, "Prepare End: %.2f .\n", RMS_TIMER->GetTime());
#endif
	STRCPY(const_cast<char *>(order.order().instrument().c_str()), ins->instrument);
	if(!IS_NULL_OR_EMPTY(ins->underlying))
		data.underlying = ins->underlying;
	else 
		data.underlying = ins->instrument;
	if (ISOPTIONS_GET_UDRLY(order.order().product().c_str(), data.underlying_product))
	{
		data.put_or_call = ins->put_or_call;
		data.contract_size = ins->contract_size;
		//LOG_INFO(LOGGER,"put_or_call:%c,contract_size:%f,underlying:%s\n", data.put_or_call, data.contract_size, data.underlying);
	}
	data.symbol = ins->symbol;
	return true;
}

/**
 * @brief Runs the new order single handler.
 * @param db_visit The database visit object.
 * @return true if the new order single is successfully handled, otherwise false.
 * @details This function first checks if the order is a repeated order, or if the order id is in conflict with
 *          existing orders in the database. If the order is a repeated order, it just sends out the execution report
 *          without modifying anything in the database. If the order id is in conflict with existing orders in the
 *          database, it returns false and logs an error message. If the order is not a repeated order and the order id
 *          is not in conflict with existing orders in the database, it then does the normal order checking flow, which
 *          includes checking the instrument level, checking the account level, and checking the dealer approval if
 *          necessary. If all the checks are successful, it creates a new order in the database and sends out the
 *          execution report. If any of the checks fail, it returns false and logs an error message.
 */
bool NewOrderSingleHandler::Run(DBVisit &db_visit)
{
#ifdef RMS_PERF_TEST
	LOG_INFO(LOGGER, "Run Begin: %.2f .\n", RMS_TIMER->GetTime());
#endif
	AccountFilter *acc_flt = db_visit.GetLeafAccFlt();
	if (acc_flt->no_of_transaction > 0 && !CheckThrottle(acc_flt))
	{
		result = RMSLogRetError(error_msg, THROTTLE_LIMIT_EXCEEDED, order.order().orderid().c_str(), acc_flt->no_of_transaction, acc_flt->transaction_interval);
		return false;
	}
	if (db_visit.GetCurOrder() != NULL)
	{
		if (!MsgRcdComparer::CompareOrderFeature(*db_visit.GetCurOrder(), order))
		{
			result = RMSLogRetError(error_msg, ORD_ID_CONFLICT, order.order().orderid().c_str());
			return false;
		}
		// The new order is considered to be sent twice. In this case, just send out the execution_report, without
		// modifying anything in the db.
		// TODO: resend exec rpt.
		result = RMS_SUCCESS;
		return true;
	}

	// Below is normal order checking flow.
	Order order_rcd;		// If checking is successful, this struct will be inserted into db.
	if (!InitializeNewOrder(order_rcd))
	{
		result = RMSLogRetError(error_msg, ORD_CREATION_FAILURE, order.order().orderid().c_str());
		return false;
	}

#ifdef RMS_PERF_TEST
	LOG_INFO(LOGGER, "After Init New Order: %.2f .\n", RMS_TIMER->GetTime());
#endif

	AccountFilter *leaf_acc = db_visit.GetLeafAccFlt();
	if (CFG->general.no_clientid == true && STRCMP(order_rcd.client_id, RMS_ANY_STRING) == 0)
	{
		order_rcd.client_id = leaf_acc->client_id;
		order_rcd.UpdateHashKeys(); // need to regenerate keys with updated clientid
	}
	if (leaf_acc->action_mode == AccountFilter::kActionModeAcceptAll)
	{
		result = RMS_SUCCESS;
	}
	else if (order.order().has_dealeraction() && order.order().dealeraction() == DEALER_ACTION_APPROVED)
	{
		result = RMS_SUCCESS;
	}
	else if (leaf_acc->action_mode == AccountFilter::kActionModeDealerApproval)
	{
		result = RMS_DEALER_APPROVAL_REQUESTED;
	}
	else
	{
		if (ISOPTIONS(order.order().product().c_str()))
		{
			result = OptionConversion<NewOrderItem>(order.order(), data);
			LOG_DEBUG(LOGGER, "open_close:%c\n", data.open_close);
			if (result != RMS_SUCCESS)
				return false;
			data.buy_new = true;// should not bypass limit checking
			//assign new value to order_rcd.
			order_rcd.open_close = data.open_close;
			if (CheckUnderlyingLevel(db_visit) != RMS_SUCCESS)
				return false;
		}
		else 
		{			
			UpdateShortSellOrNewBuy();
		}
		if (CheckInstrumentLevel(db_visit) == RMS_SUCCESS)
		{
			result = CheckAccountLevel(order_rcd, db_visit);
		}
	}

#ifdef RMS_PERF_TEST
	LOG_INFO(LOGGER, "Check Finish: %.2f .\n", RMS_TIMER->GetTime());
#endif

	if (result == RMS_SUCCESS)
	{
		if (!db_visit.CreateOrder(order_rcd))
		{
			result = RMSLogRetError(error_msg, ORD_CREATION_FAILURE, order.order().orderid().c_str());
			return false;
		}

		TradeCalculation::Run(db_visit, NULL, NULL);

		GenerateAndSendExecutionReport();
	}

#ifdef RMS_PERF_TEST
	LOG_INFO(LOGGER, "Run End: %.2f .\n", RMS_TIMER->GetTime());
#endif

	return result == RMS_SUCCESS;
}

/**
 * \brief Send ExecutionReport with reject status if order is invalid or rejected.
 *
 * \param db_visit
 */
void NewOrderSingleHandler::OnFailed(DBVisit &db_visit)
{
	GenerateAndSendExecutionReport();
}
//
//RMSErrCode NewOrderSingleHandler::OptionConversion()
//{
//	RMSErrCode result = RMS_SUCCESS;
//	// longPosQty = SODLongPos + IntradayDoneLongOpenQty - IntradyDoneShortCloseQty		//To be decided
//	// ShortPosQty = SODShortPos + IntradayDoneShortOpenQty - IntradyDoneLongCloseQty	//To be decided
//
//	OrderInfoImpl<NewOrderItem> temp(order.order());
//	real8 pos_Qty = PosFormula::GetOptionPositionQty(temp);
//	LOG_DEBUG(LOGGER, "Option PositionQty:%.2f.\n", pos_Qty);
//	if (order.order().side() == SIDE_BUY)
//	{
//		//PosQty = ShortPosQty - OSLongCloseQty //To be decided
//		// consider PosQty as total_abs_qty
//		if (pos_Qty > 0)
//		{
//			if (pos_Qty - order.order().orderqty() < 0)
//			{
//				result = RMSLogRetError(error_msg, ORD_POS_NOT_FOUND, order.order().orderid().c_str(), order.order().clientid().c_str(), order.order().account().c_str(), order.order().product().c_str(), order.order().exchange().c_str(), order.order().instrument().c_str());
//				//return error;
//			}
//			else
//			{
//				data.open_close = POSTYPE_CLOSE;
//				LOG_DEBUG(LOGGER, "Order:%s,side:%c:Position Closed.\n", order.order().orderid().c_str(), order.order().side());
//				return result;//Buy Close;
//			}
//		}
//		else
//		{
//			data.open_close = POSTYPE_OPEN;
//			LOG_DEBUG(LOGGER, "Order:%s,side:%c:Position Open.\n", order.order().orderid().c_str(), order.order().side());
//			return result;//Buy Open;
//		}
//	}
//	else if (order.order().side() == SIDE_SELL)
//	{
//		//PosQty = ShortPosQty - OSShortCloseQty //To be decided
//		// consider PosQty as total_abs_qty
//		if (pos_Qty > 0)
//		{
//			if (pos_Qty - order.order().orderqty() < 0)
//			{
//				result = RMSLogRetError(error_msg, ORD_POS_NOT_FOUND, order.order().orderid().c_str(), order.order().clientid().c_str(), order.order().account().c_str(), order.order().product().c_str(), order.order().exchange().c_str(), order.order().instrument().c_str());
//				//return error;
//			}
//			else
//			{
//				data.open_close = POSTYPE_CLOSE;
//				LOG_DEBUG(LOGGER, "Order:%s,side:%c:Position Closed.\n", order.order().orderid().c_str(), order.order().side());
//				return result;// Sell Close;
//			}
//		}
//		else
//		{
//			data.open_close = POSTYPE_OPEN;
//			LOG_DEBUG(LOGGER, "Order:%s,side:%c:Position Open.\n", order.order().orderid().c_str(), order.order().side());
//			return result;// Sell Open;
//		}
//	}
//	return result;
//}

/**
 * \brief Check if the order is buy new or short sell, if so, update the side field of the order.
 *
 * If the order is sell, check if it is sell or short sell, if short sell, change the field value.
 * If the order is buy, check if it is buy new, if so, set the buy new flag to true.
 */
void NewOrderSingleHandler::UpdateShortSellOrNewBuy()
{
#ifdef RMS_PERF_TEST
	LOG_INFO(LOGGER, "Checking Single Order Level: %.2f .\n", RMS_TIMER->GetTime());
#endif
	// If the order is sell, check if it is sell or short sell, if short sell, change the field value.
	OrderInfoImpl<NewOrderItem> temp(order.order());
	real8 total_abs_qty = PosFormula::GetPositionTotalAbsQty(temp);

	if (order.order().side() == SIDE_SELL)
	{
		if (total_abs_qty < order.order().orderqty()) // short sell.
		{
			order.mutable_order()->set_side(SIDE_SHORT_SELL);
		}
	}
	else if (order.order().side() == SIDE_BUY)
	{
		if (total_abs_qty + order.order().orderqty() > 0)
		{
			data.buy_new = true;
		}
	}
}

/**
 * \brief Check if the order is a T+1 type order.
 *
 * Check if the order is a T+1 type order, if so, check if the trading session is closed, if it is closed, check if the order has
 * intraday position with opposite side, if it has, return an error.
 */
RMSErrCode NewOrderSingleHandler::CheckT1TypeOrder(DBVisit &db_visit)
{
	// instrument must be ready, otherwise it should already failed in Prepare() function
	if (db_visit.GetIns()->tplusone == 1)
	{
		Iterator<TradingSession> trd_ss_iter(DBMGR_RMS->GetEngine());
		if (DBMGR_RMS->GetTradingSessionTable()->SelectByTrdSsID(trd_ss_iter, TradingSessionTable::TrdSsIDParam(order.order().tradingsessionid().c_str()), true) <= 0)
		{
			result = RMSLogRetError(error_msg, TRD_SS_NOT_FOUND, order.order().tradingsessionid().c_str(), "New Order", order.order().orderid().c_str(), order.order().clientid().c_str(), order.order().account().c_str());
			return result;
		}
		else
		{
			bool t1_flag = false;
			if (trd_ss_iter->archive_order == 0)//the trading session is already closed
			{
				Iterator<Positions> pos_iter(DBMGR_RMS->GetEngine());
				if (DBMGR_RMS->GetPositionsTable()->GetPositions(pos_iter,
					order.order().account().c_str(), order.order().instrument().c_str(),
					order.order().clientid().c_str(), order.order().product().c_str(), order.order().exchange().c_str()))
				{
					for (Positions *cur_pos = pos_iter.First(); cur_pos != NULL; cur_pos = pos_iter.Next())
					{
						if (cur_pos->status != Positions::kStatusClosed)
						{
							char side = (order.order().side() == SIDE_SELL) ? Positions::kSideLong : Positions::kSideShort;
							if (cur_pos->side == side && cur_pos->position_type == Positions::kPositionTypeIntraday) //if it has intraday position with opposite side
							{
								t1_flag = true;
								break;
							}
						}
					}
				}

				if (t1_flag == true)
				{
					result = RMSLogRetError(error_msg, T1_TYPE_ORDER, order.order().product().c_str(), order.order().exchange().c_str(), order.order().instrument().c_str());
					return result;
				}
			}
		}
	}

	return RMS_SUCCESS;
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
RMSErrCode NewOrderSingleHandler::CheckUnderlyingLevel(DBVisit& db_visit)
{
	result = RMS_SUCCESS;

#ifdef RMS_PERF_TEST
	LOG_INFO(LOGGER, "Checking Underlying Level: %.2f .\n", RMS_TIMER->GetTime());
#endif
	OrderInfoImpl<NewOrderItem> temp(order.order());
		
	if ((result = db_visit.GetCAList().CheckUnderlyingFilterFromLeafToRoot(temp, data.order_value, data.buy_new, data.underlying, data.symbol, data.open_close, error_msg)) == RMS_SUCCESS &&
		(result = db_visit.GetDealerCAList().CheckUnderlyingFilterFromLeafToRoot(temp, data.order_value, data.buy_new, data.underlying, data.symbol, data.open_close, error_msg)) == RMS_SUCCESS)
	{
		return result;
	}
	return result;
}

/**
 * \brief Check if the order is valid according to the instrument filter settings.
 *
 * This function checks if the order can pass the instrument filter settings. The order type/ side /price range check is against the leaf level only.
 * (meaning instrument filter setting at account level overwrite the others). The various limit check is bottom up, need to check again each limit from leaf to root.
 *
 * \param db_visit The DBVisit object.
 *
 * \return RMS_SUCCESS if the order is valid, otherwise, RMS error code.
 * 
 * Rahul + feb 10, 2025 + Added change for liquidate order, strictly do account level limit check for option order/s, not done at instrumentfilter level.
 */
RMSErrCode NewOrderSingleHandler::CheckInstrumentLevel(DBVisit &db_visit)
{
	result = RMS_SUCCESS;

#ifdef RMS_PERF_TEST
	LOG_INFO(LOGGER, "Checking Instrument Level: %.2f .\n", RMS_TIMER->GetTime());
#endif
	OrderInfoImpl<NewOrderItem> temp(order.order());
	InstrumentFilterHelper leaf_flt(db_visit.GetLeafInsFlt(), temp, error_msg);

	// check if order can pass instrument filter
	// the order type/ side /price range check is against the leaf level only. (meaning instrument filter setting at account level overwrite the others)
	// the various limit check is bottom up, need to check again each limit from leaf to root.

	if ((result = leaf_flt.ValidateOrder(data.buy_new, data.open_close)) == RMS_SUCCESS)
	{
		
		//New logic added, return success if it is liquidate order 
		// For option product instead of return for liquidate at acct\branch level, it has to iterate upto root to validate the bit combination.
		if (isLiquidateOrder() && !ISOPTIONS(order.order().product().c_str()))
		{
			LOG_INFO(LOGGER, "<%s> Liquidate order, bypass following limit check.\n", order.order().orderid().c_str());
			return RMS_SUCCESS;
		}

		if ((result = leaf_flt.CheckOrderRange(data.order_value, db_visit.GetIns()->GetRefPrice())) == RMS_SUCCESS &&
			(result = db_visit.GetCAList().CheckInstrumentFilterFromLeafToRoot(temp, data.order_value, data.buy_new, data.open_close, error_msg)) == RMS_SUCCESS &&
			(result = db_visit.GetDealerCAList().CheckInstrumentFilterFromLeafToRoot(temp, data.order_value, data.buy_new, data.open_close, error_msg)) == RMS_SUCCESS)
		{
			result = CheckT1TypeOrder(db_visit);
		}
	}
	return result;
}

/**
 * \brief Check if the order is valid according to the account filter settings.
 *
 * This function checks if the order can pass the account filter settings. The order type/ side check is against the setting on this account only.
 * The limit/margin checking is bottom up, check against all settings from leaf to root.
 *
 * \param[in] ord_rcd The order record.
 * \param[in] db_visit The DBVisit object.
 *
 * \return RMS_SUCCESS if the order is valid, otherwise, RMS error code.
 * 
 * Rahul + feb 10, 2025 + Added change for liquidate order, strictly do account level limit check for option order/s.
 */
RMSErrCode NewOrderSingleHandler::CheckAccountLevel(Order &ord_rcd, DBVisit &db_visit)
{
#ifdef RMS_PERF_TEST
	LOG_INFO(LOGGER, "Checking Account Level: %.2f .\n", RMS_TIMER->GetTime());
#endif
	result = RMS_SUCCESS;

	OrderInfoImpl<NewOrderItem> temp(order.order());
	AccountFilterHelper leaf_flt(db_visit.GetLeafAccFlt(), temp, error_msg);

	// check if order can pass instrument filter
	// the order type/ side check is against the setting on this account only
	// the limit/margin checking is bottom up, check against all settings from leaf to root
	if ((result = leaf_flt.ValidateOrder(data.buy_new)) == RMS_SUCCESS)
	{
        if (ISOPTIONS(order.order().product().c_str())) {
            //LOG_DEBUG(LOGGER, "Acct OptionValidation: OrderID:%s,Product:%s,Exchange:%s,Instrument:%s.\n", order.order().orderid().c_str(), order.order().product().c_str(), order.order().exchange().c_str(), order.order().instrument().c_str());
            // AllowOptionOrderType(_order.side(),open_close,put_or_call,auth_order_type);
            result = OptionValidation(db_visit, order.order(), data);
            if (result != RMS_SUCCESS)
                return result;
        } 
		else if (isLiquidateOrder()) 
		{
            LOG_INFO(LOGGER, "<%s,%s> Liquidate order, bypass following limit check.\n", order.order().orderid().c_str(), order.order().product().c_str());
            return RMS_SUCCESS;
        }
		// Get current cash & im of orders under <Acc, Ins>.
		CashImData cash_im = GetIMAndCashChangeOfAccIns(db_visit, ord_rcd);
		InstrumentFilter *leaf_ins = db_visit.GetLeafInsFlt();

		if ((result = db_visit.GetCAList().CheckAccountFilterFromLeafToRoot(*leaf_ins, temp, cash_im, data.order_value, error_msg)) == RMS_SUCCESS)
		{
			result = db_visit.GetDealerCAList().CheckAccountFilterFromLeafToRoot(*leaf_ins, temp, cash_im, data.order_value, error_msg);
		}
	}

	return result;
}

/**
 * \brief Generate and send an execution report.
 *
 * This function generates an execution report based on the current order and the result of the order processing.
 * The execution report is then sent to the client.
 *
 * \note The execution report is sent regardless of whether the order is accepted or rejected.
 */
void NewOrderSingleHandler::GenerateAndSendExecutionReport()
{
	ExecutionReport report;

	OPTIONAL_COPY_M2M(report, order.order(), positionid, false);
	report.set_clordid(order.order().clordid());
	report.clear_origclordid();
	report.set_orderid(order.order().orderid());
	OPTIONAL_COPY_M2M(report, order.order(), clientid, false);
	OPTIONAL_COPY_M2M(report, order.order(), account, false);
	report.set_execid("NONE");
	report.set_exchange(order.order().exchange());
	report.set_instrument(order.order().instrument().c_str());
	report.set_product(order.order().product());
	if (result == RMS_DEALER_APPROVAL_REQUESTED)
	{
		report.set_exectranstype(EXEC_TRANS_TYPE_DEALERACTION);
		report.set_ordstatus(STATUS_PENDING_NEW);
		report.set_exectype(STATUS_PENDING_NEW);
		report.set_dealeraction(DEALER_ACTION_PENDING_APPROVAL);
	}
	else
	{
		report.set_exectranstype(EXEC_TRANS_TYPE_NEW);
		report.set_ordstatus(result == RMS_SUCCESS ? STATUS_NEW : STATUS_REJECT);
		report.set_exectype(result == RMS_SUCCESS ? STATUS_NEW : STATUS_REJECT);
	}
	report.set_orderqty(order.order().orderqty());
	OPTIONAL_COPY_M2M(report, order.order(), showqty, false);
	report.set_price(data.order_price);
	report.set_ordertype(order.order().ordertype());
	if (order.order().side() == SIDE_SHORT_SELL)
		report.set_side(SIDE_SELL);
	else
		report.set_side(order.order().side());
	OPTIONAL_COPY_M2M(report, order.order(), currency, false);
	OPTIONAL_COPY_M2M(report, order.order(), settlcurrency, false);
	OPTIONAL_COPY_M2M(report, order.order(), timeinforce, false);
	OPTIONAL_COPY_M2M(report, order.order(), expiredate, false);
	report.set_leavesqty(0);
	report.set_cumqty(0);
	report.set_avgprice(0);
	report.set_transacttime(order.order().transacttime());
	if (result != RMS_SUCCESS)
	{
		report.set_ordrejreason(result);
		report.set_text(error_msg.c_str());
	}
	if (ISOPTIONS(order.order().product().c_str()))
	{
		report.set_openclose(data.open_close);
		report.set_putorcall(data.put_or_call);
		//LOG_DEBUG(LOGGER, "Set open_close:%c,put_or_call:%c\n", data.open_close, data.put_or_call);
	}
	SendExecutionReport(report);
}

/**
 * Initialize the Order object with the values from report.
 * This function is similar to that in OrderReplaceHandler,
 * but it does not copy the optional fields.
 *  
 * Rahul + 16 Jan, 2025 + If underlying is not present in the report, then it is set to the instrument.
 *			Bug fix: Underlying was not being set in the order object & to avoid position IsValid() failure for non option product.
 */
bool NewOrderSingleHandler::InitializeNewOrder(Order &ord_rcd)
{
	try
	{
		ord_rcd.order_id = order.order().orderid().c_str();
		ord_rcd.client_id = order.order().clientid().c_str();
		ord_rcd.trading_acct = order.order().account().c_str();
		ord_rcd.exchange = order.order().exchange().c_str();
		ord_rcd.product = order.order().product().c_str();
		ord_rcd.instrument = order.order().instrument().c_str();
		ord_rcd.side = boost::lexical_cast<int4>(order.order().side());
		ord_rcd.order_type = boost::lexical_cast<int4>(order.order().ordertype());
		ord_rcd.order_qty = boost::lexical_cast<real8>(order.order().orderqty());
		ord_rcd.order_price = data.order_price;
		OPTIONAL_COPY_M2DB(ord_rcd, order.order(), time_inforce, timeinforce, false);
		OPTIONAL_COPY_STRING_M2DB(ord_rcd, order.order(), expire_date, expiredate, false);
		OPTIONAL_COPY_STRING_M2DB(ord_rcd, order.order(), trading_session_id, tradingsessionid, false);
		ord_rcd.exec_qty = 0;
		ord_rcd.exec_price = 0;
		ord_rcd.order_time = order.order().ordertime().c_str();
		if (!IS_NULL_OR_EMPTY(data.underlying))
			ord_rcd.underlying = data.underlying;
		else
			ord_rcd.underlying = order.order().instrument().c_str();
		if (ISOPTIONS(order.order().product().c_str()))
		{
			ord_rcd.open_close = data.open_close;
			ord_rcd.put_or_call = data.put_or_call;
			ord_rcd.contract_size = data.contract_size;
			//LOG_DEBUG(LOGGER, "Set open_close:%c,put_or_call:%c\n", data.open_close, data.put_or_call);
		}
#ifdef PERFORMANCE_TEST1	
		Timer rmsTime;
		rmsTime.Start();
#endif

		ord_rcd.UpdateHashKeys();
#ifdef PERFORMANCE_TEST1	
		LOG_INFO(LOGGER, "\t InitializeNewOrder \t%f\n", rmsTime.GetElapse(true));//true 
		//LOG_INFO(LOGGER, "\t InitializeNewOrder SIDE %d, KEY %I64u \t%f\n", ord_rcd.side, ord_rcd.key_AccNInsNCltNPrdNXchgNSideOrderByPriceAsc,rmsTime.GetElapse(true));//tru
#endif

	}
	catch (...)
	{
		return false;
	}
	return true;
}

/**
 * Check if the order is a liquidate order (sell or buy new).
 *
 * The result is determined by the side and buy_new flag of the order.
 * If the side is sell, return true.
 * If the side is buy and buy_new is false, return true.
 * Otherwise, return false.
 */
//
bool NewOrderSingleHandler::isLiquidateOrder()
{
	//buy_new and short sell was already initilized inside UpdateShortSellOrNewBuy
	if ((order.order().side() == SIDE_BUY && !data.buy_new) || order.order().side() == SIDE_SELL)
		return true;


	return false;
}
/**
 * \brief Check if the order is within the throttle interval.
 *
 * This function checks if the order is within the throttle interval defined by the account filter.
 * If the order is within the throttle interval, it returns false. Otherwise, it returns true.
 */
bool NewOrderSingleHandler::CheckThrottle(AccountFilter *acc_flt)
{
	Iterator<AccFlt> iter(DBMGR_RMS->GetEngine());
	//if(DBMGR_RMS->AccFltTbl()->SelectByAccNClt(iter,
	//			AccNClt(acc_flt->account, acc_flt->client_id)) > 0)
	//HASHKEYTYPEC key = HashHelper::GetHashKey(acc_flt->account, acc_flt->client_id);
	ImdbHelper::KeyHelper keyhelper;
	ImdbHelper::KeyType key = keyhelper.GetKey(acc_flt->account, acc_flt->client_id);
	if (DBMGR_RMS->AccFltTbl()->SelectByHashKeyAccNClt(iter,
		AccountFilterTable::HashKey(key)) > 0)
	{
		AccFlt *acc_flt = iter.First();
		if (acc_flt->throttle_time.getat(acc_flt->throttle_index) == EMPTY_STRING)
		{
			LOG_DEBUG(LOGGER, "Account:%s,Throttle_index:%d,Throttle_timestamp:%s\n", acc_flt->account, acc_flt->throttle_index, order.order().ordertime().c_str());
			acc_flt->throttle_time.insert(order.order().ordertime(), acc_flt->throttle_index);
			acc_flt->throttle_index = (acc_flt->throttle_index + 1) % acc_flt->no_of_transaction;
			if (!iter.Update())
			{
				LOG_ERROR(LOGGER, "Error Update\n");
			}
			return true;
		}
		else
		{
			boost::posix_time::ptime time2;
			Utility::GetDateTimeFromStr(order.order().ordertime(), time2);
			boost::posix_time::ptime time1;
			Utility::GetDateTimeFromStr(acc_flt->throttle_time.getat(acc_flt->throttle_index), time1);
			boost::posix_time::time_duration td = time2 - time1;
			if (td.total_seconds() > acc_flt->transaction_interval)
			{
				LOG_DEBUG(LOGGER, "Account:%s,Throttle_index:%d,Throttle_timestamp:%s\n", acc_flt->account, acc_flt->throttle_index, order.order().ordertime().c_str());
				acc_flt->throttle_time.putat(acc_flt->throttle_index, order.order().ordertime());
				acc_flt->throttle_index = (acc_flt->throttle_index + 1) % acc_flt->no_of_transaction;
				if (!iter.Update())
				{
					LOG_ERROR(LOGGER, "Error Update");
				}
				return true;
			}
			else
				return false;
		}
	}
	return true;
}
//
//RMSErrCode NewOrderSingleHandler::OptionValidation(DBVisit& db_visit)
//{
//	RMSErrCode result = RMS_SUCCESS;
//	AccountFilter* opt_acc_flt = db_visit.GetLeafAccFlt();
//	LOG_DEBUG(LOGGER,"side:%c,open_close:%c,put_or_call:%c,contract_size:%f,underlying:%s,authorized_order_type:%ld\n", order.order().side(), data.open_close, data.put_or_call, data.contract_size, data.underlying, opt_acc_flt->authorized_order_type);
//	if (data.open_close == POSTYPE_OPEN)
//	{
//		//LOG_DEBUG(LOGGER,"Open_close:Open\n");
//		if ((order.order().side() == SIDE_BUY) && (!BIT_CONTAINS(opt_acc_flt->authorized_order_type, MASK(25)))) //Long Option Allowed
//		{
//			result = RMSLogRetError(error_msg, INVALID_OPT_ORD_TYPE_FOR_ACC_FLT, "Long Option", opt_acc_flt->path, opt_acc_flt->client_id, opt_acc_flt->account);
//		}
//		else if (order.order().side() == SIDE_SELL)
//		{
//			// Put & Naked Put && Cash Secured Put
//			if ((data.put_or_call == Order::kPut) && (BIT_CONTAINS(opt_acc_flt->authorized_order_type, MASK(26))) && (BIT_CONTAINS(opt_acc_flt->authorized_order_type, MASK(29))))
//			{
//				result = RMSLogRetError(error_msg, INVALID_OPT_ORD_TYPE_FOR_ACC_FLT, "Naked & Cash Secured Put", opt_acc_flt->path, opt_acc_flt->client_id, opt_acc_flt->account);
//			}
//			//Call
//			else if (data.put_or_call == Order::kCall)
//			{
//				if (!BIT_CONTAINS(opt_acc_flt->authorized_order_type, MASK(27)))//Naked Call Allowed
//				{
//					if (!BIT_CONTAINS(opt_acc_flt->authorized_order_type, MASK(28))) //Covered Call Allowed
//					{
//						result = RMSLogRetError(error_msg, INVALID_OPT_ORD_TYPE_FOR_ACC_FLT, "Covered Call", opt_acc_flt->path, opt_acc_flt->client_id, opt_acc_flt->account);
//					}
//					else
//					{
//						//Requirement: NetOptionQty = (SODShortPos - IntradayDoneLongCloseQty + IntradayDoneShortOpenQty + OSShortOpenQty + Qty) * ContractSize
//						real8 NetOptionQty = 0.0;
//						real8 BeforeNetOptionQty = 0.0;
//						if (!IS_NULL_OR_EMPTY(data.underlying))
//						{
//							BeforeNetOptionQty = PosFormula::GetNetOptionQtyWithoutOrdQty(order.order().clientid().c_str(), order.order().account().c_str(), order.order().product().c_str()
//								, order.order().exchange().c_str(), data.underlying, order.order().side(), data.open_close, data.put_or_call);
//						}
//						else
//						{
//							LOG_ERROR(LOGGER, "Option underlying IS_NULL_OR_EMPTY, for Option Instrument:%s, underlying:%s.\n", order.order().instrument().c_str(), data.underlying);
//						}
//						NetOptionQty = BeforeNetOptionQty + (order.order().orderqty() * data.contract_size);
//
//						//requirement: NetStockQty = SODLongPos - SOSShortPos + IntradayDoneLongQty - IntradayDoneShortQty - OSShortQty
//						real8 NetStockQty = 0.0;
//						if (!IS_NULL_OR_EMPTY(data.underlying))
//						{
//							NetStockQty = PosFormula::GetNetStockQty(order.order().clientid().c_str(), order.order().account().c_str(), "ES"
//								, order.order().exchange().c_str(), data.underlying, order.order().side());
//						}
//						else
//						{
//							LOG_ERROR(LOGGER,"Stock underlying IS_NULL_OR_EMPTY, for Option Instrument:%s, underlying:%s.\n",order.order().instrument().c_str(), data.underlying);
//						}
//						LOG_DEBUG(LOGGER, "For Option Instrument:%s,NetStockQty:%f & NetOptionQty:%f\n", order.order().instrument().c_str(), NetStockQty , NetOptionQty);
//						//NetStockQty = SODLongPos - SOSShortPos + IntradayDoneLongQty - IntradayDoneShortQty - OSShortQty
//						//NetOptionQty = (SODShortPos - IntradayDoneLongCloseQty + IntradayDoneShortOpenQty + OSShortOpenQty + Qty) * ContractSize
//						if (NetStockQty < NetOptionQty)
//						{
//							result = RMSLogRetError(error_msg, INVALID_OPT_ORD_TYPE_FOR_ACC_FLT, "Insufficient Stock position to cover", opt_acc_flt->path, opt_acc_flt->client_id, opt_acc_flt->account);
//						}
//					}
//				}
//			}
//		}
//		//else
//		//{
//		//	LOG_DEBUG(LOGGER, "Else side:%c,open_close:%c,put_or_call:%c,contract_size:%f,underlying:%s,authorized_order_type:%ld\n", order.order().side(), data.open_close, data.put_or_call, data.contract_size, data.underlying, opt_acc_flt->authorized_order_type);
//		//}
//	}
//	//else
//	//	LOG_DEBUG(LOGGER, "Open_close:Close.\n");
//	return result;
//}
// ----------------------------------------------------------------------------------------------------------------------------------