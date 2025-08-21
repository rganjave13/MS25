#ifndef __EXECUTION_REPORT_0_HANDLER_H__
#define __EXECUTION_REPORT_0_HANDLER_H__

#include "execution_report_handler.h"

struct Order;
// STATUS_NEW
class ExecutionReport_0_Handler: public ExecutionReport_Handler
{
protected:
	virtual bool ValidateReport();

	virtual bool LoadOrder(DBVisit &db_visit);

	virtual bool UpdateOrderValue(DBVisit &db_visit);

	virtual bool ValidateCurOrder(DBVisit &db_visit);

	virtual bool ProcessCurOrder(DBVisit &db_visit);

private:
	bool InitializeNewOrder(Order &order, DBVisit &db_visit);
};

#endif