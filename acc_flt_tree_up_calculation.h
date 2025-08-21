#ifndef __ACC_FLT_TREE_UP_CALCULATION_H__
#define __ACC_FLT_TREE_UP_CALCULATION_H__

#include "rms_tbls.h"
#include "rms_rcd_distri_proxy.h"
#include "trade_info.h"

class AccFltTreeUpCalculation
{
public:
	static void Run(const AccFltPair &child, const InsFltPair &child_ins_flt = InsFltPair(), RMSRcdDistriProxy broadcast = RMSRcdDistriProxy(true));

	static void Run(const char *clt, const char *acc, const char *prd, const char *xchg, const char *ins, const OrdPair &ord, const PosPair &pos,
		RMSRcdDistriProxy broadcast = RMSRcdDistriProxy(true));

private:
	AccFltTreeUpCalculation() {}
	~AccFltTreeUpCalculation() {}

	static void UpdateAndBroadcast(std::set<int>& set_curr_line, int4 cur_line,
		const AccFltPair &child, const InsFltPair &child_ins_flt, AccFlt *acc_flt, 
		Iterator<AccFlt>& acc_flt_iter, RMSRcdDistriProxy broadcast);

	static void UpdateAccountFilter(int4& cur_line, Iterator<AccFlt>& acc_flt_iter, AccFlt *acc_flt, Ins *ins_,
								  const OrdPair &ord, const PosPair &pos, 
								  OrdInfo* ord_param, PosInfo* pos_param,
								  RMSRcdDistriProxy& broadcast);

	static bool UpdateAndBroadcast(Iterator<AccFlt>& acc_flt_iter, AccFlt *acc_flt, Ins *ins_,
												 const OrdPair &ord, const PosPair &pos, 
												 OrdInfo* ord_param, PosInfo* pos_param,
												 RMSRcdDistriProxy& broadcast);
};

#endif