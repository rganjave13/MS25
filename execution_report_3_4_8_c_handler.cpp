#include "execution_report_3_4_8_c_handler.h"
#include "trade_calculation.h"
#include "rms_imdb_mgr.h"


/**
 * @brief Update order value based on the price in the execution report.
 * @param[in] db_visit The database visit object.
 * @return true if the update is successful, false otherwise.
 * @details This function updates order value from Execution Report and checks if the report is valid.
 * 		It checks if Price is present and if it is valid. If not, it returns false.
 * 		The order value is calculated as the product of the order quantity and the price multiplied by the contract size.
 */
bool ExecutionReport_3_4_8_C_Handler::UpdateOrderValue(DBVisit &db_visit)
{
	Ins *ins = db_visit.GetIns();

	STRCPY(const_cast<char *>(report.instrument().c_str()), ins->instrument);

	if (report.has_price())
	{
		data.order_price = report.price();
		data.order_value = report.orderqty() * data.order_price * ins->contract_size;
		return true;
	}
	else
	{
		result = RMSLogRetError(error_msg, MSG_FIELD_MISSING, "Price");
		return false;
	}
}

/**
 * @brief Process the current order in the database.
 * @param[in] db_visit The database visit object.
 * @return true if the processing is successful, otherwise false.
 * @details This function processes the current order in the database.
 * 		It first copies the current order to the heap.
 * 		Then it updates the order value based on the Execution Report and checks if the report is valid.
 * 		Finally it runs the trade calculation using the updated order value and the original order value.
 * 		If any step fails, it logs an error and returns false.
 */
bool ExecutionReport_3_4_8_C_Handler::ProcessCurOrder(DBVisit &db_visit)
{
	Ord *old_ord = DBMGR_RMS->OrdTbl()->CopyToHeap(*db_visit.GetCurOrder());
	if (!UpdateOrder(db_visit))
	{
		result = RMSLogRetError(error_msg, ORD_UPDATE_FAILURE, report.orderid().c_str());
		return false;
	}

	// Calculate
	//return (result = db_visit.Calculate(error_msg)) == RMS_SUCCESS;
	TradeCalculation::Run(db_visit, old_ord, NULL);
	DBMGR_RMS->OrdTbl()->Destroy(old_ord);
	return true;
}

/**
 * @brief Pre-check for Execution Report.
 * @param[in] msg The Execution Report message to be checked.
 * @return The error code of the pre-check result.
 * @details This function first checks if the order id is empty. If yes, it returns RMS_ERROR_ORD_NOT_FOUND.
 * 		Then it tries to select the order from the database using the order id. If no order is found, it logs a message and returns RMS_ERROR_ORD_NOT_FOUND.
 * 		If the order is found, it returns RMS_SUCCESS.
 */
RMSErrCode ExecutionReport_3_4_8_C_Handler::PreCheck(mercury::net::messages::ExecutionReport &msg)
{
	if (msg.orderid().empty())
		return RMS_ERROR_ORD_NOT_FOUND;

	Iterator<Order> order_iter(DBMGR_RMS->GetEngine());
	RMS_TRANS_BEGIN;

	if (DBMGR_RMS->GetOrderTable()->SelectByOrderID(order_iter, dbStringParam(msg.orderid().c_str())) <= 0)
	{
		LOG_INFO(LOGGER, "Ignore execution report:(%s), since order:(%s) does not exist\n", msg.execid().c_str(), msg.orderid().c_str());
		RMS_TRANS_END;
		return RMS_ERROR_ORD_NOT_FOUND;
	}
	RMS_TRANS_END;
	return RMS_SUCCESS;
}

/**
 * @brief Delete the current order in the database.
 * @param[in] db_visit The database visit object.
 * @return true if the deletion is successful, otherwise false.
 * @details This function deletes the current order in the database.
 * 		It first tries to delete the order. If the deletion fails, it returns false.
 * 		If the deletion is successful, it returns true.
 */
bool ExecutionReport_3_4_8_C_Handler::UpdateOrder(DBVisit &db_visit)
{
	try
	{
		if (!db_visit.DeleteCurOrder())
			return false;
	}
	catch (...)
	{
		return false;
	}
	return true;
}