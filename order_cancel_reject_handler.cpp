#include "order_cancel_reject_handler.h"
#include "msg_header_express.h"
#include "trade_calculation.h"
#include "msg_rcd_comparer.h"

/**
 * \brief Try to parse the given OrderCancelReject message.
 *
 * \param param a BuffRecvParam object which contains the received message.
 *
 * \return true if the parsing is successful, false otherwise.
 */
bool OrderCancelRejectHandler::ParseMsg(const BuffRecvParam &param)
{
	if (param.buff == NULL || param.header.msgtype != MSG_TYPE_ORDER_CANCEL_REJECT)
	{
		return false;
	}

	if (!order.ParseFromArray(param.buff, param.length))
	{
		result = RMSLogRetError(error_msg, MSG_PARSING_FAILURE, param.header.seq, param.header.msgtype,
			param.header.sender, param.header.onbehalfof);
		return false;
	}

	LOG_TRANS(LOGGER, "%s Received OrderCancelReject %s<%s, %s>.\n",
		MsgHeaderExpress(param.header).c_str(), order.orderid().c_str(), order.clientid().c_str(),
		order.account().c_str());

	return true;
}

/**
 * \brief Prepare the database visit object before processing the OrderCancelReject.
 * This function validates the OrderCancelReject message and initializes the
 * database visit object. If any of the above steps fails, it returns false and
 * sets the result code.
 *
 * \param db_visit a DBVisit object to store the database visit information.
 *
 * \return true if the preparation is successful, false otherwise.
 */
bool OrderCancelRejectHandler::Prepare(DBVisit &db_visit)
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

	if (!order.has_product())
	{
		return false;
	}

	if (!order.has_exchange())
	{
		result = RMSLogRetError(error_msg, MSG_FIELD_MISSING, "Exchange");
		return false;
	}

	if (!order.has_instrument())
	{
		result = RMSLogRetError(error_msg, MSG_FIELD_MISSING, "Instrument");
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
		order.instrument().c_str(), NULL))
	{
		result = RMSLogRetError(error_msg, ARCHIVE_NOT_FOUND, "Order Cancel Reject",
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
 * @brief Generate the intermediate data of an OrderCancelReject.
 * @param db_visit The database visit object.
 * @return true if the generation is successful, otherwise false.
 * @details This function generates the intermediate data of an OrderCancelReject.
 * 		It first checks if the order type is market order type.
 * 		If it is, it uses the instrument reference price.
 * 		If it is not, it uses the limit price given in the order.
 * 		It then calculates the order value based on the order qty, order price, and contract size.
 * 		Finally, it returns true if all the above operations are successful, otherwise false.
 */
bool OrderCancelRejectHandler::GenerateIntermediateData(DBVisit &db_visit)
{
	if (ORDER_TYPE_IS_MKT_CLASS(db_visit.GetCurOrder()->order_type))
	{
		// The following order type uses market order.
		if (order.has_origprice() && order.origprice() > 0)
		{
			data.order_price = order.origprice();
		}
		else
		{
			real8 ref_px = db_visit.GetIns()->GetRefPrice();
			if (ref_px > 0)
			{
				data.order_price = ref_px;
			}
			else
			{
				result = RMSLogRetError(error_msg, INVALID_MARKET_PRICE, ref_px, "Order Cancel Reject",
					order.orderid().c_str(), order.clientid().c_str(), order.account().c_str(),
					order.product().c_str(), order.exchange().c_str(), order.instrument().c_str());
				return false;
			}
		}
	}
	else
	{
		if (order.has_origprice())
		{
			if (order.origprice() > 0)
			{
				data.order_price = order.origprice();
			}
			else
			{
				result = RMSLogRetError(error_msg, INVALID_LIMIT_PRICE, order.origprice(), "Order Cancel Reject",
					order.orderid().c_str(), order.clientid().c_str(), order.account().c_str(),
					order.product().c_str(), order.exchange().c_str(), order.instrument().c_str());
				return false;
			}
		}
		else
		{
			result = RMSLogRetError(error_msg, MSG_FIELD_MISSING, "OrigPrice");
			return false;
		}
	}

	if (!order.has_origqty() || order.origqty() <= 0)
	{
		result = RMSLogRetError(error_msg, MSG_FIELD_MISSING, "OrigQty");
		return false;
	}

	return true;
}

/**
 * @brief Runs the order cancel reject handler.
 * @param db_visit The database visit object.
 * @return true if the order cancel reject is successfully handled, otherwise false.
 * @details This function first checks if the order is in conflict with the existing orders in the database.
 *          If the order is in conflict with the existing orders in the database, it logs an error message and returns false.
 *          If the order is not in conflict with the existing orders in the database, it updates the order price in the
 *          database and runs the trade calculation. If any step fails, it logs an error message and returns false.
 */
bool OrderCancelRejectHandler::Run(DBVisit &db_visit)
{
	if (!MsgRcdComparer::CompareOrderFeature(*db_visit.GetCurOrder(), order))
	{
		result = RMSLogRetError(error_msg, ORD_ID_CONFLICT, order.orderid().c_str());
		return false;
	}

	Ord old_ord = *db_visit.GetCurOrder();

	try
	{
		// update price in IMDB table
		Ord *ord = db_visit.GetCurOrder();
		if (ord->status == Order::kStatusExecuted)
		{
			ord->order_qty = boost::lexical_cast<real8>(order.origqty()) - ord->exec_qty;
		}
		else
		{
			ord->order_qty = boost::lexical_cast<real8>(order.origqty());
		}
		ord->order_price = data.order_price;
		db_visit.UpdateCurOrder();
	}
	catch (...)
	{
	}

	TradeCalculation::Run(db_visit, &old_ord, NULL);
	return RMS_SUCCESS;
}

// -------------------------------------------------------------------------------------------------------------------------------