#include "execution_report_h_handler.h"
#include "trade_calculation.h"
#include "acc_flt_tree_up_calculation.h"
#include "rms_imdb_mgr.h"
#include "msg_rcd_comparer.h"
#include "pos_formula.h"
#include "ord_formula.h"
#include "acc_flt_formula.h"

/**
 * @brief Update order value based on the price in the execution report.
 * @param[in] db_visit The database visit object.
 * @return true if the update is successful, false otherwise.
 * @details This function updates order value from Execution Report and checks if the report is valid.
 * 		It checks if LastPrice and LastShare are present and if they are valid. If not, it returns false.
 * 		It also checks if the quantity of the report is greater than the quantity of the order. If so, it returns false.
 */
bool ExecutionReport_H_Handler::UpdateOrderValue(DBVisit &db_visit)
{
	Ins *ins = db_visit.GetIns();

	STRCPY(const_cast<char *>(report.instrument().c_str()), ins->instrument);

	if (report.has_cumqty() && report.has_avgprice())
	{
		data.order_price = report.avgprice();
		data.order_value = report.cumqty() * data.order_price * ins->contract_size;
		return true;
	}
	else
	{
		result = RMSLogRetError(error_msg, MSG_FIELD_MISSING, "LastPrice or LastShare");
		return false;
	}
}

/**
 * @brief Process the current order in the database.
 * @param[in] db_visit The database visit object.
 * @return true if the processing is successful, otherwise false.
 * @details This function processes the current order in the database.
 * 		It first loads the current position and checks if the report is valid.
 * 		If the report is valid, it cancels the open quantity of the current position and updates the order value.
 * 		Then it runs the trade calculation using the updated order value and the original order value.
 * 		If any step fails, it logs an error and returns false.
 * 		After the calculation, it checks if the open quantity of the current position is empty.
 * 		If so, it deletes the current position.
 */
bool ExecutionReport_H_Handler::ProcessCurOrder(DBVisit &db_visit)
{
	InstrumentFilter *leaf_ins = db_visit.GetLeafInsFlt();
	AccountFilter *leaf_acc = db_visit.GetLeafAccFlt();
	if (leaf_ins == NULL)
		return false;

	// Get current position.
	Positions *cur_pos = NULL;
	if (report.has_positionid())
	{
		cur_pos = db_visit.LoadCurPos(report.positionid().c_str(), leaf_acc->account, leaf_acc->client_id);
	}
	else
	{
		cur_pos = db_visit.LoadCurPos(report.orderid().c_str(), leaf_acc->account, leaf_acc->client_id);
	}

	if (cur_pos == NULL)
	{
		result = RMSLogRetError(error_msg, POS_NOT_FOUND, report.orderid().c_str(), report.clientid().c_str(), report.account().c_str(),
			report.product().c_str(), report.exchange().c_str(), report.instrument().c_str());
		return false;
	}
	if (!MsgRcdComparer::ComparePosFeature(*cur_pos, report))
	{
		result = RMSLogRetError(error_msg, ARCHIVE_CONFLICT, "Execution Report", report.orderid().c_str(),
			report.clientid().c_str(), report.account().c_str(), report.product().c_str(),
			report.exchange().c_str(), report.instrument().c_str());
		return false;
	}

	Pos old_pos = *cur_pos;
	PosFormula::CancelTrade(cur_pos, report.side(), report.cumqty(), report.avgprice(), leaf_acc,
		leaf_ins, db_visit.GetIns());

	if (!db_visit.UpdateCurPos())
	{
		result = RMSLogRetError(error_msg, POS_UPDATE_FAILURE, report.orderid().c_str());
		return false;
	}

	Ord old_ord;
	Ord *ord = db_visit.GetCurOrder();
	if (ord == NULL)
	{
		old_ord.order_id = NULL;
	}
	else
	{
		old_ord = *ord;
	}

	if (!UpdateOrder(db_visit))
	{
		result = RMSLogRetError(error_msg, ORD_UPDATE_FAILURE, report.orderid().c_str());
		return false;
	}

	//return (result = db_visit.Calculate(error_msg)) == RMS_SUCCESS;
	TradeCalculation::Run(db_visit, (old_ord.order_id == NULL ? NULL : &old_ord), &old_pos);

	if (cur_pos->open_qty == 0) //remove the position when the open qty is empty
	{
		DeletePos(cur_pos, RMSRcdDistriProxy(true));
	}

	return true;
}

/**
 * @brief Update order based on the execution report.
 * @param[in] db_visit The database visit object.
 * @return true if the order is updated successfully, false otherwise.
 * @details This function updates the order with the execution report.
 * 		It first gets the order from the database visit object.
 * 		If the order is NULL, it returns false.
 * 		Then it updates the order with the report and checks if the update is successful.
 * 		If not, it returns false.
 * 		Finally, it returns true.
 */
bool ExecutionReport_H_Handler::UpdateOrder(DBVisit &db_visit)
{
	try
	{
		Order *order = db_visit.GetCurOrder();
		if (order == NULL)
			return false;

		order->exec_price = report.avgprice();
		order->exec_qty = report.cumqty();
		order->order_qty = report.orderqty() - report.cumqty();
		order->order_price = report.price();

		if (report.cumqty() == 0)//meaning, the order has not executed now
		{
			order->status = Order::kStatusNotYetExecuted;
			order->est_cost_to_close = 0;
		}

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
 * @brief Delete a position from database.
 *
 * @param[in] item Pointer to the position to be deleted.
 * @param[in] broadcast The broadcast proxy.
 *
 * @return True if the deletion is successful, false otherwise.
 *
 * @details This function deletes a position from database.
 * 		It first loads the current position and checks if the position exists.
 * 		If the position does not exist, it logs an error and returns false.
 * 		Then it deletes the position from the database.
 * 		After that, it updates the account filter based on the deleted position.
 * 		Finally, it broadcasts the updated account filter and returns true.
 */
bool ExecutionReport_H_Handler::DeletePos(Positions *item, RMSRcdDistriProxy broadcast)
{
	RMS_TRANS_BEGIN;

	Iterator<Positions> iter(DBMGR_RMS->GetEngine());
	//if(DBMGR_RMS->GetPositionsTable()->SelectByPosIDNAccNClt(iter, PosIDNAccNClt(item->position_id,
	//	item->trading_acct, item->client_id)) <= 0)

	//HASHKEYTYPEC Searchkey = HashHelper::GetHashKey(item->position_id, item->trading_acct, item->client_id);
	ImdbHelper::KeyHelper keyhelper;
	ImdbHelper::KeyType Searchkey = keyhelper.GetKey(item->position_id, item->trading_acct, item->client_id);
	if (DBMGR_RMS->GetPositionsTable()->SelectByHashKeyPosIDNAccNClt(iter, Searchkey) <= 0)
	{
		RMSLogError(POS_NOT_FOUND, item->position_id, item->client_id, item->trading_acct, item->product, item->exchange,
			item->instrument);
		return false;
	}
	PosPair pos(true, iter.First());

	Iterator<AccFlt> acc_flt_iter(DBMGR_RMS->GetEngine());

	//HASHKEYTYPEC key = HashHelper::GetHashKey(pos.new_->trading_acct, pos.new_->client_id);
	//ImdbHelper::KeyHelper keyhelper;
	ImdbHelper::KeyType key = keyhelper.GetKey(pos.new_->trading_acct, pos.new_->client_id);
	//if(DBMGR_RMS->AccFltTbl()->SelectByAccNClt(acc_flt_iter, AccNClt(pos.new_->trading_acct, pos.new_->client_id)) <= 0)
	if (DBMGR_RMS->AccFltTbl()->SelectByHashKeyAccNClt(acc_flt_iter, AccountFilterTable::HashKey(key)) <= 0)
	{
		RMSLogError(ACC_FLT_NOT_FOUND, EMPTY_STRING, pos.new_->client_id, pos.new_->trading_acct);
		return false;
	}
	AccFltPair acc_flt(true, acc_flt_iter.First());

	broadcast.BroadcastPos(pos.new_, true);
	if (!iter.Remove())
	{
		RMSLogError(POS_UPDATE_FAILURE, item->position_id);
		return false;
	}

	// Update leaf AccFlt.
	PosInfo pos_info;
	if (!CreatePosInfo(pos_info, acc_flt.new_, pos.old))
	{
		return false;
	}

	AccFltFormula::RemovePosition(acc_flt.new_, pos_info);
	if (!acc_flt_iter.Update())
	{
		RMSLogError(ACC_FLT_UPDATE_FAILURE, acc_flt.new_->path, acc_flt.new_->client_id, acc_flt.new_->account);
		return false;
	}
	broadcast.BroadcastAccFlt(acc_flt.new_);

	AccFltTreeUpCalculation::Run(acc_flt, InsFltPair(), broadcast);

	RMS_TRANS_END;
	return true;
}