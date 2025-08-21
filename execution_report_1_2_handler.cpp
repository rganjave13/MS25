#include "execution_report_1_2_handler.h"
#include "trade_calculation.h"
#include "msg_rcd_comparer.h"
#include "pos_formula.h"
#include "ord_formula.h"
#include "rms_mgr_ref.h"

/**
 * @brief Validate Execution Report
 * @details Validate report and check if TradeDate exists
 * @return true if report is valid, false otherwise
 */
bool ExecutionReport_1_2_Handler::ValidateReport()
{
	if (!ExecutionReport_Handler::ValidateReport())
	{
		return false;
	}

	if (!report.has_tradedate())
	{
		result = RMSLogRetError(error_msg, MSG_FIELD_MISSING, "TradeDate");
		return false;
	}

	return true;
}

/**
 * @brief Update order value from Execution Report
 * @param db_visit database visit object
 * @return true if order value is updated successfully, false otherwise
 * @details This function updates order value from Execution Report and checks if the report is valid.
 * 		It checks if LastPrice and LastShare are present and if they are valid. If not, it returns false.
 * 		It also checks if the quantity of the report is greater than the quantity of the order. If so, it returns false.
 */
bool ExecutionReport_1_2_Handler::UpdateOrderValue(DBVisit &db_visit)
{
	Ins *ins = db_visit.GetIns();

	if (report.has_lastprice() && report.has_lastshares() && report.lastshares() > 0 && report.lastprice() > 0)
	{
		data.order_price = report.lastprice();
		data.order_value = report.lastshares() * data.order_price * ins->contract_size;
	}
	else
	{
		result = RMSLogRetError(error_msg, MSG_FIELD_MISSING, "LastPrice or LastShare");
		return false;
	}

	/*To handle reports received before order replace response
	if(db_visit.GetCurOrder()->order_qty < report.lastshares())
	{
		result = RMSLogRetError(error_msg, QTY_EXCEEDED, report.lastshares(), db_visit.GetCurOrder()->order_qty);
		return false;
	}*/
	STRCPY(const_cast<char *>(report.instrument().c_str()), ins->instrument);

	return true;
}

/**
 * @brief Process current order based on Execution Report
 * @details This function processes current order based on Execution Report. It checks if the report is valid.
 * 		It loads the current position from database and checks if the report is consistent with the position.
 * 		If the report is valid, it updates the current position and order based on the report and checks if the update is successful.
 * 		It also calculates orders based on the report.
 * @param db_visit database visit object
 * @return true if the current order is processed successfully, false otherwise
 * 
 * Rahul + 28 Jan, 2025 + added option position opposite side position closing part.
 * Rahul + 24 Feb, 2025 + added b_genereate_new_position_id and new_position_id in case of position_id with closed position already exist.
 */
bool ExecutionReport_1_2_Handler::ProcessCurOrder(DBVisit &db_visit)
{
	InstrumentFilter *leaf_ins = db_visit.GetLeafInsFlt();
	AccountFilter *leaf_acc = db_visit.GetLeafAccFlt();

	Positions *cur_pos = NULL;
	Pos old_pos;
	std::string generated_position_id = "";
	if (report.has_positionid())
	{
		cur_pos = db_visit.LoadCurPos(report.positionid().c_str(), leaf_acc->account, leaf_acc->client_id);
	}
	else
	{
		cur_pos = db_visit.LoadCurPos(report.orderid().c_str(), leaf_acc->account, leaf_acc->client_id);
	}

	if (cur_pos != NULL)
	{
		// Check if the position is already closed
		if ((cur_pos->status == Positions::kStatusClosed))// || (cur_pos->open_qty - cur_pos->closed_qty) == 0.0)
		{
			//LOG_DEBUG(LOGGER, "Position %s is already closed. Creating a new position.\n", cur_pos->position_id);
			cur_pos = NULL; // Treat as a new position
			generated_position_id = GenerateNewPositionID(db_visit, report.orderid().c_str(), report.account().c_str(), report.clientid().c_str());
			LOG_DEBUG(LOGGER, "New position ID %s generated for order %s.\n", generated_position_id.c_str(), report.orderid().c_str());
		}
		else
		{
			//LOG_DEBUG(LOGGER, "Position found for order %s, side:%c, lastshares:%f,lastprice:%f.\n", report.orderid().c_str(), report.side(), report.lastshares(), report.lastprice());
			if (!MsgRcdComparer::ComparePosFeature(*cur_pos, report))
			{
				result = RMSLogRetError(error_msg, ARCHIVE_CONFLICT, "Execution Report", report.orderid().c_str(),
					report.clientid().c_str(), report.account().c_str(), report.product().c_str(),
					report.exchange().c_str(), report.instrument().c_str());
				return false;
			}

			old_pos = *cur_pos;
			PosFormula::Trade(cur_pos, report.side(), report.lastshares(),
				report.lastprice(), report.orderid().c_str(), leaf_acc, leaf_ins, db_visit.GetIns());
			db_visit.UpdateCurPos();
			LOG_DEBUG(LOGGER, "Position updated for order %s.\n", report.orderid().c_str());
		}
	}
	
	if (cur_pos == NULL)
	{	
		//LOG_DEBUG(LOGGER, "Position not found for order %s, side:%c, lastshares:%f,lastprice:%f.\n", report.orderid().c_str(), report.side(), report.lastshares(), report.lastprice());
		real8 remaining_qty = 0.0;
        // Check if the product is an option. If it is, we need to handle the position accordingly.
        // This includes checking for existing opposite side positions and updating them if necessary.
        // If no opposite side position exists, we will create a new position based on the report details.
        if (ISOPTIONS(report.product().c_str()))
		{
			//Add option position opposite side position closing part.
			//LOG_DEBUG(LOGGER, "Product is option for order %s.\n", report.orderid().c_str());
			//check if the option position is already exit for same client, account, product, exchange, instrument, underlying, putorcall and Opposite side
			//if yes, then update the existing position
			Positions* opp_side_pos = NULL;
			opp_side_pos = db_visit.LoadOppositeSidePos(report.account().c_str(), report.clientid().c_str(), report.instrument().c_str(), report.product().c_str(), report.exchange().c_str(), report.side());
			if (opp_side_pos != NULL)
			{
				//LOG_DEBUG(LOGGER, "Opposite side position found for order %s.\n", report.orderid().c_str());
				remaining_qty = db_visit.UpdatePosToClose(opp_side_pos, report.side(), report.lastshares(), report.lastprice(), leaf_acc, leaf_ins, db_visit.GetIns());
				//LOG_DEBUG(LOGGER, "Remaining qty for position %s is %f.\n", opp_side_pos->position_id, remaining_qty);
			}
			else
			{
				remaining_qty = report.lastshares();
				//LOG_DEBUG(LOGGER, "Opposite side position not found for order %s. proccessed to add fresh.\n", report.orderid().c_str());
			}
		}
		else
		{
			remaining_qty = report.lastshares();
		}
		//LOG_DEBUG(LOGGER, "Creating new position for order %s, remaining_qty:%f.\n", report.orderid().c_str(), remaining_qty);
		old_pos.position_id = NULL;
		char open_time[DATETIME_SIZE];
		Utility::GetUTCDateTimeStrOfNow(open_time, sizeof(open_time) / sizeof(char));
		Positions position;
		GeneratePosition(position, open_time, leaf_ins, db_visit.GetIns(), leaf_acc, db_visit.GetCurOrder(), remaining_qty, generated_position_id);
		if (!db_visit.CreateCurPos(position))
		{
			result = RMSLogRetError(error_msg, POS_CREATION_FAILURE, report.orderid().c_str());
			return false;
		}
		cur_pos = db_visit.GetCurPos();
	}

	Order old_ord;
	if (!UpdateOrder(old_ord, db_visit))
	{
		result = RMSLogRetError(error_msg, POS_UPDATE_FAILURE, report.orderid().c_str());
		return false;
	}


#ifdef RMS_PERF_TEST
	LOG_INFO(LOGGER, "Execution Report 1 Run End: %.2f .\n", RMS_TIMER->GetTime());
#endif

	// Calculate orders.
	//return (result = db_visit.Calculate(error_msg)) == RMS_SUCCESS;
	TradeCalculation::Run(db_visit, &old_ord, (old_pos.position_id == NULL ? NULL : &old_pos));
	//LOG_DEBUG(LOGGER, "TradeCalculation::Run() done.\n");
	return true;
}

/**
 * Generate a position from an execution report and some related data.
 *
 * @param[out] position The generated position.
 * @param[in] open_time The time when the position is opened.
 * @param[in] ins_flt The instrument filter of the position.
 * @param[in] ins The instrument of the position.
 * @param[in] account The account filter of the position.
 * @param[in] ord The order that the position is for.
 * @param[in] remaining_qty for position. For OPT will based on opposite side position. For non OPT will be same as lastshares.
 *
 * @note This function does not check if the parameters are valid or not.
 * 
 * Rahul + 28 Jan, 2025 + added remaining_qty for position to handle option position opposite side position closing part. kept non OPT same as lastshares.
 * Rahul + 24 Feb, 2025 + added b_genereate_new_position_id and new_position_id in case of position_id with closed position already exist.
 * 
 */
void ExecutionReport_1_2_Handler::GeneratePosition(Positions &position, const char *open_time, const InstrumentFilter *ins_flt,
	const Instrument *ins, const AccountFilter *account, const Order *ord, real8 remaining_qty, const std::string& new_position_id)
{
	//assert(!IS_NULL_OR_EMPTY(open_time) && ins_flt != NULL && 
		//ins != NULL && account != NULL && ord != NULL);

	if (IS_NULL_OR_EMPTY(open_time) || ins_flt == NULL || ins == NULL || account == NULL || ord == NULL)
	{
		return;
	}
	if (!IS_NULL_OR_EMPTY(new_position_id.c_str()))
	{
		//LOG_DEBUG(LOGGER, "New position ID %s generated for order %s.\n", new_position_id.c_str(), report.orderid().c_str());
		position.position_id = new_position_id.c_str();
		position.ref_position_id = report.orderid().c_str();
	}
	else
	{
		//LOG_DEBUG(LOGGER, "Position ID %s generated for order %s.\n", report.orderid().c_str(), report.orderid().c_str());
		position.position_id = report.orderid().c_str();
		OPTIONAL_COPY_STRING_M2DB(position, report, ref_position_id, positionid, false);
	}
	//LOG_DEBUG(LOGGER, "position_id: %s.\n", position.position_id);	
	OPTIONAL_COPY_STRING_M2DB(position, report, trading_acct, account, false);
	if (CFG->general.no_clientid == true && STRCMP(report.clientid().c_str(), RMS_ANY_STRING) == 0)
	{
		position.client_id = account->client_id;
	}
	else
	{
		OPTIONAL_COPY_STRING_M2DB(position, report, client_id, clientid, false);
	}
	OPTIONAL_COPY_STRING_M2DB(position, report, product, product, false);
	position.exchange = report.exchange().c_str();
	position.instrument = report.instrument().c_str();
	position.underlying = ord->underlying;
	if (report.side() == SIDE_SHORT_SELL ||
		report.side() == SIDE_SELL)
		position.side = Positions::kSideShort;
	else
		position.side = Positions::kSideLong;
	
	position.position_type = Positions::kPositionTypeIntraday;
	position.settlement_status = Positions::kPositionStatusOutstanding;
	position.open_qty = report.lastshares();
	position.open_px = report.lastprice();
	if (remaining_qty == report.lastshares())
	{
		position.status = Positions::kStatusOpen;
		position.closed_qty = 0;
		position.closed_px = 0;
	}
	else if (remaining_qty == 0.0)
	{
		position.status = Positions::kStatusClosed;
		position.closed_qty = report.lastshares();
		position.closed_px = report.lastprice();
	}
	else if (remaining_qty > 0.0 && remaining_qty != report.lastshares())
	{
		position.status = Positions::kStatusHalfClosed;
		position.closed_qty = report.lastshares() - remaining_qty;
		position.closed_px = report.lastprice();
	}
	LOG_DEBUG(LOGGER, "Position %s status is %s.\n", position.position_id,
		(position.status == Positions::kStatusOpen) ? "open" :
		(position.status == Positions::kStatusClosed) ? "closed" : "Halfclosed");
	if (report.has_currency())
		position.trading_curr = report.currency().c_str();
	if (IS_NULL_OR_EMPTY(position.trading_curr))
		position.trading_curr = ins_flt->trading_curr;
	OPTIONAL_COPY_STRING_M2DB(position, report, settle_curr, settlcurrency, false);
	if (IS_NULL_OR_EMPTY(position.settle_curr))
		position.settle_curr = position.trading_curr;
	position.open_date = open_time;
	// trade date has been checked in Prepare()
	position.trade_date = report.tradedate().c_str();
	position.trading_session_id = ord->trading_session_id;
	position.open_close = ord->open_close;
	position.put_or_call = ord->put_or_call;
	position.contract_size = ord->contract_size;
	position.UpdateHashKeys();
	PosFormula::Calculate(&position, *account, *ins_flt, *ins);
}

/**
 * Update an order based on the execution report.
 *
 * @param[out] old_ord the old order
 * @param[in] db_visit the database visit object
 * @return true if the order is updated successfully, false otherwise
 */
bool ExecutionReport_1_2_Handler::UpdateOrder(Ord &old_ord, DBVisit &db_visit)
{
	try
	{
		Order *order = db_visit.GetCurOrder();
		if (order == NULL)
			return false;
		//LOG_DEBUG(LOGGER, "CurOrder order:%s with order->order_qty:%f, order->exec_price:%f, order->exec_qty:%f\n", report.orderid().c_str(), order->order_qty, order->exec_price, order->exec_qty);
		old_ord = *order;
		order->status = Order::kStatusExecuted;
		order->order_qty -= (real8)report.lastshares();
		order->exec_price = (order->exec_price * order->exec_qty + report.lastprice() *
			report.lastshares()) / (order->exec_qty + report.lastshares());
		order->exec_qty += (real8)report.lastshares();
		//LOG_DEBUG(LOGGER, "UpdateCurOrder order %s with order->order_qty:%f, order->exec_price:%f, order->exec_qty:%f\n", report.orderid().c_str(), order->order_qty, order->exec_price, order->exec_qty);
		if (!db_visit.UpdateCurOrder())
			return false;
	}
	catch (...)
	{
		return false;
	}
	return true;
}

/**
 * Generate a new position ID based on the base existing position ID, by adding positionID_count.
 *
 * @param[in] db_visit the database visit object
 * @param[in] base_position_id the base position ID
 * @param[in] account the account
 * @param[in] client_id the client ID
 * @return the new position ID
 */
std::string ExecutionReport_1_2_Handler::GenerateNewPositionID(DBVisit& db_visit, const char* base_position_id, const char* account, const char* client_id)
{
	// Create a set to store existing position IDs
	std::unordered_set<std::string> existing_position_ids;

	// Populate the set with existing position IDs
	Iterator<Positions>* pos_iter = db_visit.GetPosIter();
	if (pos_iter != nullptr)
	{
		for (Positions* pos = pos_iter->First(); pos != nullptr; pos = pos_iter->Next())
		{
			if (std::strcmp(pos->trading_acct, account) == 0 && std::strcmp(pos->client_id, client_id) == 0)
			{
				existing_position_ids.insert(pos->position_id);
			}
		}
	}

	// Generate a new position ID
	int counter = 1;
	std::string new_position_id;
	do
	{
		new_position_id = std::string(base_position_id) + "_" + std::to_string(counter);
		if (new_position_id.length() > LEN_POSITION_ID)
		{
			/*
			* Example:If base_position_id is "ORDER1234567890" and the counter is 1, the generated position ID would be "ORDER1234567890_1". 
			* If this exceeds the maximum length, it will truncate characters from the front to fit within the limit, resulting in "DER1234567890_1".
			*/
			// Truncate characters from the front of base_position_id
			int excess_length = new_position_id.length() - LEN_POSITION_ID;
			new_position_id = std::string(base_position_id).substr(excess_length) + "_" + std::to_string(counter);
		}
		counter++;
	} while (existing_position_ids.find(new_position_id) != existing_position_ids.end());

	return new_position_id;
}


