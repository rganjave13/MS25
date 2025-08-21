#ifndef __EXECUTION_REPORT_G_HANDLER_H__
#define __EXECUTION_REPORT_G_HANDLER_H__

#include "execution_report_handler.h"

//EXEC_TYPE_TRADE_CORRECT
//handle trade correct request from user
class ExecutionReport_G_Handler: public ExecutionReport_Handler
{
protected:
	virtual bool UpdateOrderValue(DBVisit &db_visit);
	virtual bool ProcessCurOrder(DBVisit &db_visit);

private:
	bool UpdateOrder(DBVisit &db_visit);
};

#endif