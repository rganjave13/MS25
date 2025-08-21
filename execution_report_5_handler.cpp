#include "execution_report_5_handler.h"
#include "trade_calculation.h"
#include "ord_formula.h"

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
bool ExecutionReport_5_Handler::ProcessCurOrder(DBVisit &db_visit)
{
	Ord old_ord = *db_visit.GetCurOrder();
	if (!UpdateOrder(db_visit))
	{
		result = RMSLogRetError(error_msg, ORD_UPDATE_FAILURE, report.orderid().c_str());
		return false;
	}

	TradeCalculation::Run(db_visit, &old_ord, NULL);
	return true;
}

/**
 * @brief Update the current order in the database.
 * @param[in] db_visit The database visit object.
 * @return true if the update is successful, otherwise false.
 * @details This function updates the current order in the database.
 * 		It first checks if the current order exists.
 * 		Then it updates the order value based on the Execution Report and checks if the report is valid.
 * 		Finally it updates the current order in the database.
 * 		If any step fails, it logs an error and returns false.
 */
bool ExecutionReport_5_Handler::UpdateOrder(DBVisit &db_visit)
{
	try
	{
		Order *order = db_visit.GetCurOrder();
		if (order == NULL)
			return false;

		order->order_qty = static_cast<real8>(report.orderqty() - order->exec_qty);
		if (report.has_price() && report.price() > 0)
			order->order_price = report.price();

		if (!db_visit.UpdateCurOrder())
			return false;
		LOG_INFO(LOGGER, "Order updated successfully with:Order Qty[%f], Price[%f]\n",
			order->order_qty, order->order_price);
	}
	catch (...)
	{
		return false;
	}
	return true;
}
/**
 * @brief Update the order value from Execution Report.
 * @param[in] db_visit The database visit object.
 * @return true if the update is successful, otherwise false.
 * @details This function updates the order value from Execution Report.
 * 		It copies the instrument name from the report to the order.
 * 		If any step fails, it logs an error and returns false.
 */
bool ExecutionReport_5_Handler::UpdateOrderValue(DBVisit &db_visit)
{
	Ins *ins = db_visit.GetIns();

	STRCPY(const_cast<char *>(report.instrument().c_str()), ins->instrument);
	return true;
}