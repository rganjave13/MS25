#ifndef __EXECUTION_REPORT_1_2_HANDLER_H__
#define __EXECUTION_REPORT_1_2_HANDLER_H__

#include "execution_report_handler.h"
#define LEN_POSITION_ID		20
struct Order;
struct Positions;
struct Instrument;
struct AccountFilter;
struct InstrumentFilter;
// STATUS_PART_FILL | STATUS_FILL
class ExecutionReport_1_2_Handler: public ExecutionReport_Handler
{
protected:
	virtual bool ValidateReport();

	virtual bool UpdateOrderValue(DBVisit &db_visit);

	virtual bool ProcessCurOrder(DBVisit &db_visit);

private:
	void GeneratePosition(Positions &position, const char *open_time, const InstrumentFilter *ins_flt, 
		const Instrument *ins, const AccountFilter *account, const Order *ord, real8 remaining_qty,const std::string& new_position_id);

	bool UpdateOrder(Order &old_ord, DBVisit &db_visit);
	std::string GenerateNewPositionID(DBVisit &db_visit,const char *base_position_id, const char *account, const char *client_id);
};

#endif