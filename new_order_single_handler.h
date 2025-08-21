#ifndef __NEW_ORDER_SINGLE_HANDLER_H__
#define __NEW_ORDER_SINGLE_HANDLER_H__

#include "order_handler.h"
#include "standard_intermediate_data.h"

struct Order;
struct Instrument;
class NewOrderSingleHandler: public OrderHandler
{
protected:
	bool ParseMsg(const BuffRecvParam &param);
	bool Prepare(DBVisit &db_visit);
	bool GenerateIntermediateData(DBVisit &db_visit);
	bool Run(DBVisit &db_visit);
	void OnFailed(DBVisit &db_visit);

private:
	void UpdateShortSellOrNewBuy();

	//RMSErrCode OptionConversion();
	RMSErrCode CheckUnderlyingLevel(DBVisit& db_visit);

	RMSErrCode CheckInstrumentLevel(DBVisit &db_visit);

	RMSErrCode CheckAccountLevel(Order &ord_rcd, DBVisit &db_visit);

	RMSErrCode CheckT1TypeOrder(DBVisit &db_visit);

	void GenerateAndSendExecutionReport();		

	bool InitializeNewOrder(Order &ord_rcd);

	StandardIntermediateData data;
	mercury::net::messages::NewOrderSingle order;

	bool isLiquidateOrder();
	bool CheckThrottle(AccountFilter *acc_flt);

	//RMSErrCode OptionValidation(DBVisit& db_visit);
};

#endif