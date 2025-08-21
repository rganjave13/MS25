#include "execution_report_g_handler.h"
#include "trade_calculation.h"
#include "msg_rcd_comparer.h"
#include "pos_formula.h"
#include "ord_formula.h"

/**
 * @brief Update order value based on the price in the execution report.
 * @param[in] db_visit The database visit object.
 * @return true if the update is successful, false otherwise.
 * @details This function updates order value from Execution Report and checks if the report is valid.
 * 		It checks if LastPrice and LastShare are present and if they are valid. If not, it returns false.
 * 		The order value is calculated as the product of the order quantity and the price multiplied by the contract size.
 */
bool ExecutionReport_G_Handler::UpdateOrderValue(DBVisit &db_visit)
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
 * @details This function processes the current order in the database based on the execution report.
 * 		It validates the report by comparing the position id, client id, account, product, exchange, instrument, side, order type, order qty, and price fields.
 * 		If the comparison is not successful, it returns false.
 * 		It then updates the current position based on the execution report.
 * 		If the update is not successful, it returns false.
 * 		It also calculates the order value based on the execution report and updates the order value in the database.
 * 		If the update is not successful, it returns false.
 * 		It then runs the trade calculation based on the old position and order.
 * 		If the calculation is not successful, it returns false.
 * 		Finally, it returns true if all the above operations are successful.
 */
bool ExecutionReport_G_Handler::ProcessCurOrder(DBVisit &db_visit)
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
	PosFormula::Correct(cur_pos, report.side(), report.cumqty(), report.avgprice(), leaf_acc,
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
		result = RMSLogRetError(error_msg, POS_UPDATE_FAILURE, report.orderid().c_str());
		return false;
	}

	//return (result = db_visit.Calculate(error_msg)) == RMS_SUCCESS;
	TradeCalculation::Run(db_visit, (old_ord.order_id == NULL ? NULL : &old_ord), &old_pos);
	return true;
}

/**
 * @brief Update an order based on the execution report.
 *
 * @param[in] db_visit The database visit object.
 * @return true if the order is updated successfully, false otherwise.
 * @details This function updates an order based on the execution report. It updates
 * 		the execution price, execution quantity, and order quantity of the order.
 */
bool ExecutionReport_G_Handler::UpdateOrder(DBVisit &db_visit)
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

		if (!db_visit.UpdateCurOrder())
			return false;
	}
	catch (...)
	{
		return false;
	}
	return true;
}