#include "common.h"
#include "acc_flt_formula.h"
#include "ins_flt_formula.h"
#include "udr_flt_formula.h"
#include "acc_flt_tree_up_calculation.h"
#include <set>


/**
 * @brief This function calculates and updates the instrument filter and underlying filter tree
 *        for the given order change.
 * @param acc_flt The account filter that the given order change belongs to.
 * @param ins The instrument on which the order change is made.
 * @param ord The order pair that includes the old and new order.
 * @param broadcast The broadcast proxy to broadcast the updated instrument filter and underlying filter.
 */
void AccFltTreeUpCalculation_RunOnInsFltNUdrFlt(const AccFlt *acc_flt, const Ins *ins, const OrdPair &ord, RMSRcdDistriProxy broadcast)
{
	//assert(acc_flt != NULL && ins != NULL);

	if( acc_flt == NULL || ins == NULL )
	{
		return;
	}

	if(!ord.HasValue())
		return;

	Iterator<InsFlt> ins_flt_iter(DBMGR_RMS->GetEngine());
	//if(DBMGR_RMS->InsFltTbl()->SelectByInsNLineNPrdNXchg(ins_flt_iter, 
		//InsNLineNPrdNXchg(ins->instrument, acc_flt->line, ins->product, ins->exchange)) > 0)
	//HASHKEYTYPEC key = HashHelper::GetHashKey(ins->instrument, acc_flt->line, ins->product, ins->exchange);
	ImdbHelper::KeyHelper keyhelper;
	ImdbHelper::KeyType key = keyhelper.GetKey(ins->instrument, acc_flt->line, ins->product, ins->exchange);

	if(DBMGR_RMS->InsFltTbl()->SelectByHashKeyInsNLineNPrdNXchg(ins_flt_iter, 
		InstrumentFilterTable::HashKey(key))  > 0)
	{
		InsFltPair ins_flt(true, ins_flt_iter.First());
		if(ord.old != NULL)
			InsFltFormula::DecreCalculate(ins_flt.new_, ord.old, ins);
		if(ord.new_ != NULL)
			InsFltFormula::IncreCalculate(ins_flt.new_, ord.new_, ins);

		Iterator<UdrFlt> udr_flt_iter(DBMGR_RMS->GetEngine());

		key = keyhelper.GetKey(ins_flt.old->underlying, acc_flt->line, ins->product, ins->exchange);
		//if(DBMGR_RMS->UdrFltTbl()->SelectByUdrNLineNPrdNXchg(udr_flt_iter, 
			//UdrNLineNPrdNXchg(ins_flt.old->underlying, acc_flt->line, ins->product, ins->exchange)) > 0)
		if(DBMGR_RMS->UdrFltTbl()->SelectByHashKeyUdrNLineNPrdNXchg(udr_flt_iter,
			UnderlyingFilterTable::HashKey(key)) > 0)
		{
			UdrFlt *udr_flt = udr_flt_iter.First();
			UdrFltFormula::DecreCalculate(udr_flt, ins_flt.old);
			UdrFltFormula::IncreCalculate(udr_flt, ins_flt.new_);
			if(!udr_flt_iter.Update())
				return;
			broadcast.BroadcastUdrFlt(udr_flt, acc_flt);
		}

		if(!ins_flt_iter.Update())
			return;
		broadcast.BroadcastInsFlt(ins_flt.new_, acc_flt);
	}
}

/**
 * \brief Update the account filter and instrument filter based on the given information.
 *
 * This function is called by the position calculation.
 *
 * \param child The changed account filter.
 * \param child_ins_flt The changed instrument filter corresponding to the account filter.
 * \param broadcast The broadcast handler to broadcast the updated account filter and instrument filter.
 */
void AccFltTreeUpCalculation::Run(const AccFltPair &child, const InsFltPair &child_ins_flt /* = InsFltPair() */, RMSRcdDistriProxy broadcast /*= RMSRcdDistriProxy(true)*/)
{
	//assert(child.HasValue());

	if(!child.HasValue())
	{
		return;
	}

	int4 cur_line = (child.old != NULL) ? child.old->parent_line : child.new_->parent_line;
	
	//this is to avoid double calculation for the path
	//for example root\CQSG will be called both for dealers and leaf calculation
	std::set<int> set_curr_line;

	RMS_TRANS_BEGIN;
	while(cur_line >= 0)
	{
		Iterator<AccFlt> acc_flt_iter(DBMGR_RMS->GetEngine());
		if(DBMGR_RMS->AccFltTbl()->SelectByLine(acc_flt_iter, dbInt4Param(cur_line)) <= 0)
			break;
		
		AccFlt *acc_flt = acc_flt_iter.First();
		UpdateAndBroadcast(set_curr_line, cur_line, child, child_ins_flt, acc_flt, acc_flt_iter, broadcast);

		if(acc_flt->IsRoot())
			break;
		cur_line = acc_flt->parent_line;
	}

	// dealer.
	{
		cur_line = -1;
		Iterator<AccFlt> dealer_acc_flt_iter(DBMGR_RMS->GetEngine());
		if(child.old != NULL)
		{
			//DBMGR_RMS->AccFltTbl()->SelectByAccNTrdrNClt(dealer_acc_flt_iter, AccNTrdrNClt(EMPTY_STRING, child.old->trader, child.old->client_id));
			#ifdef PERFORMANCE_TEST1
			Timer t_obj;
			t_obj.Start();
			{
				LOG_INFO(LOGGER, "Transaction Begin 1: %f\n", t_obj.GetElapse(false)); 
			}
			#endif

			//HASHKEYTYPEC key = HashHelper::GetHashKey(EMPTY_STRING, child.old->trader, child.old->client_id);
			ImdbHelper::KeyHelper keyhelper;
			ImdbHelper::KeyType key = keyhelper.GetKey(EMPTY_STRING, child.old->trader, child.old->client_id);
			DBMGR_RMS->AccFltTbl()->SelectByHashKeyAccNTrdrNClt(dealer_acc_flt_iter, AccountFilterTable::HashKey(key));

			#ifdef PERFORMANCE_TEST1	
			{
				LOG_INFO(LOGGER, "Transaction End 1: %f\n", t_obj.GetElapse(false)); 
			}
			#endif
		}
		else if(child.new_ != NULL)
		{
			#ifdef PERFORMANCE_TEST1
			Timer t_obj;
			t_obj.Start();
			{
				LOG_INFO(LOGGER, "Transaction Begin 2: SelectByHashKeyAccNTrdrNClt : %f\n", t_obj.GetElapse(false)); 
			}
			#endif

			//HASHKEYTYPEC key = HashHelper::GetHashKey(EMPTY_STRING, child.new_->trader, child.new_->client_id);
			//DBMGR_RMS->AccFltTbl()->SelectByAccNTrdrNClt(dealer_acc_flt_iter, AccNTrdrNClt(EMPTY_STRING, child.new_->trader, child.new_->client_id));
			ImdbHelper::KeyHelper keyhelper;
			ImdbHelper::KeyType key = keyhelper.GetKey(EMPTY_STRING, child.new_->trader, child.new_->client_id);
			DBMGR_RMS->AccFltTbl()->SelectByHashKeyAccNTrdrNClt(dealer_acc_flt_iter, AccountFilterTable::HashKey(key));
			#ifdef PERFORMANCE_TEST1	
			{
				LOG_INFO(LOGGER, "Transaction End 2: SelectByHashKeyAccNTrdrNClt: %f\n", t_obj.GetElapse(false)); 
			}
			#endif			
		}
		AccFlt *dealer_acc_flt = dealer_acc_flt_iter.First();
		if(dealer_acc_flt != NULL)
			cur_line = dealer_acc_flt->line;
	}

	while(cur_line >= 0)
	{
		Iterator<AccFlt> acc_flt_iter(DBMGR_RMS->GetEngine());
		if(DBMGR_RMS->AccFltTbl()->SelectByLine(acc_flt_iter, dbInt4Param(cur_line)) <= 0)
			break;
		
		AccFlt *acc_flt = acc_flt_iter.First();

		//check if the curr line is already been calculated
		std::set<int>::iterator itt = set_curr_line.find(cur_line);
		if(itt == set_curr_line.end())
		{
			UpdateAndBroadcast(set_curr_line, cur_line, child, child_ins_flt, acc_flt, acc_flt_iter, broadcast);
		}
		
		if(acc_flt->IsRoot())
			break;
		cur_line = acc_flt->parent_line;
	}
	RMS_TRANS_END;
}

/**
 * @brief UpdateAndBroadcast 
 * Update the account filter and instrument filter recursively and broadcast the result.
 * @param set_curr_line The set of lines that have been processed.
 * @param cur_line The current line to be processed.
 * @param child The account filter pair to be updated.
 * @param child_ins_flt The instrument filter pair to be updated.
 * @param acc_flt The account filter to be updated.
 * @param acc_flt_iter The iterator of the account filter.
 * @param broadcast The broadcast proxy.
 */
void AccFltTreeUpCalculation::UpdateAndBroadcast(std::set<int>& set_curr_line, int4 cur_line, 
						const AccFltPair &child, const InsFltPair &child_ins_flt, AccFlt *acc_flt, 
						Iterator<AccFlt>& acc_flt_iter, RMSRcdDistriProxy broadcast)
{
	set_curr_line.insert(cur_line);

	if(child.old != NULL)
		AccFltFormula::RemoveChildValue(acc_flt, child.old);
	if(child.new_ != NULL)
		AccFltFormula::AddChildValue(acc_flt, child.new_);
	if(!acc_flt_iter.Update())
		return;
	broadcast.BroadcastAccFlt(acc_flt);

	InsFlt* ins_flt_any = (child_ins_flt.old != NULL) ? child_ins_flt.old : child_ins_flt.new_;
	if(ins_flt_any != NULL)
	{
		Iterator<InsFlt> ins_flt_iter(DBMGR_RMS->GetEngine());
		/*HASHKEYTYPEC key = HashHelper::GetHashKey(ins_flt_any->instrument,
			cur_line, ins_flt_any->product, ins_flt_any->exchange);*/
		ImdbHelper::KeyHelper keyhelper;
		ImdbHelper::KeyType key = keyhelper.GetKey(ins_flt_any->instrument,
			cur_line, ins_flt_any->product, ins_flt_any->exchange);
		//if(DBMGR_RMS->InsFltTbl()->SelectByInsNLineNPrdNXchg(ins_flt_iter, InsNLineNPrdNXchg(ins_flt_any->instrument,
			//cur_line, ins_flt_any->product, ins_flt_any->exchange)) > 0)
		if(DBMGR_RMS->InsFltTbl()->SelectByHashKeyInsNLineNPrdNXchg(ins_flt_iter,
			InstrumentFilterTable::HashKey(key)) > 0)	
		{
			InsFlt *ins_flt = ins_flt_iter.First();
			if(child_ins_flt.old != NULL)
				InsFltFormula::DecreCalculate(ins_flt, child_ins_flt.old);
			if(child_ins_flt.new_ != NULL)
				InsFltFormula::IncreCalculate(ins_flt, child_ins_flt.new_);
			if(!ins_flt_iter.Update())
				return;
			broadcast.BroadcastInsFlt(ins_flt, acc_flt);

			if(!IS_NULL_OR_EMPTY(ins_flt->underlying))
			{
				Iterator<UdrFlt> udr_flt_iter(DBMGR_RMS->GetEngine());

				//HASHKEYTYPEC key = HashHelper::GetHashKey(ins_flt->underlying, cur_line,
					//ins_flt->product, ins_flt->exchange);
				ImdbHelper::KeyHelper keyhelper;
				ImdbHelper::KeyType Searchkey = keyhelper.GetKey(ins_flt->underlying, cur_line,
					ins_flt->product, ins_flt->exchange);

				//if(DBMGR_RMS->UdrFltTbl()->SelectByUdrNLineNPrdNXchg(udr_flt_iter, UdrNLineNPrdNXchg(ins_flt->underlying, cur_line,
				//	ins_flt->product, ins_flt->exchange)) > 0)
				if(DBMGR_RMS->UdrFltTbl()->SelectByHashKeyUdrNLineNPrdNXchg(udr_flt_iter, 
					UnderlyingFilterTable::HashKey(key)) > 0)
				{
					UdrFlt *udr_flt = udr_flt_iter.First();
					if(child_ins_flt.old != NULL)
						UdrFltFormula::DecreCalculate(udr_flt, child_ins_flt.old);
					if(child_ins_flt.new_ != NULL)
						UdrFltFormula::IncreCalculate(udr_flt, child_ins_flt.new_);
					if(!udr_flt_iter.Update())
						return;
					broadcast.BroadcastUdrFlt(udr_flt, acc_flt);
				}
			}
		}
	}
}

/**
 * @brief Update the account filter for the given order change.
 *        This function starts from the given line and goes up the tree, updating the account filter
 *        and instrument filter recursively. It also broadcasts the updated account filter and instrument filter.
 * @param cur_line The current line to be processed.
 * @param acc_flt_iter The iterator of the account filter.
 * @param acc_flt The account filter to be updated.
 * @param ins_ The instrument on which the order change is made.
 * @param ord The order pair that includes the old and new order.
 * @param pos The position pair that includes the old and new position.
 * @param ord_param The order parameter array.
 * @param pos_param The position parameter array.
 * @param broadcast The broadcast proxy.
 */
void AccFltTreeUpCalculation::UpdateAccountFilter(int4& cur_line, Iterator<AccFlt>& acc_flt_iter, AccFlt *acc_flt, Ins *ins_,
												  const OrdPair &ord, const PosPair &pos, 
												  OrdInfo* ord_param, PosInfo* pos_param,
												  RMSRcdDistriProxy& broadcast)
{
	while(cur_line >= 0)
	{
		// branch acc flt
		if(DBMGR_RMS->AccFltTbl()->SelectByLine(acc_flt_iter, dbInt4Param(cur_line)) <= 0)
			break;

		acc_flt = acc_flt_iter.First();

		if (!UpdateAndBroadcast(acc_flt_iter, acc_flt, ins_, ord, pos, ord_param, pos_param, broadcast))
		{
			return;
		}

		if(acc_flt->IsRoot())
			break;
		cur_line = acc_flt->parent_line;
	}
}

/**
 * @brief Update the account filter by the given order and position change, and broadcast the updated account filter.
 *        This function updates the account filter by removing the old order and position, and adding the new order and position.
 *        It also broadcasts the updated account filter. If the update fails, it returns false.
 * @param acc_flt_iter The iterator of the account filter.
 * @param acc_flt The account filter to be updated.
 * @param ins_ The instrument on which the order and position change is made.
 * @param ord The order pair that includes the old and new order.
 * @param pos The position pair that includes the old and new position.
 * @param ord_param The order parameter array.
 * @param pos_param The position parameter array.
 * @param broadcast The broadcast proxy.
 * @return true if the update is successful, false otherwise.
 */
bool AccFltTreeUpCalculation::UpdateAndBroadcast(Iterator<AccFlt>& acc_flt_iter, AccFlt *acc_flt, Ins *ins_,
												 const OrdPair &ord, const PosPair &pos, 
												 OrdInfo* ord_param, PosInfo* pos_param,
												 RMSRcdDistriProxy& broadcast)
{
		if(ord.old != NULL)
			AccFltFormula::RemoveOrder(acc_flt, ord_param[0]);
		if(ord.new_ != NULL)
			AccFltFormula::AddOrder(acc_flt, ord_param[1]);
		if(pos.old != NULL)
			AccFltFormula::RemovePosition(acc_flt, pos_param[0]);
		if(pos.new_ != NULL)
		{
			AccFltFormula::RevertPLAndExposureBeforeAddingNewPosition(acc_flt, pos_param[1], pos.old);
			AccFltFormula::AddPosition(acc_flt, pos_param[1]);
		}
		
		if(!acc_flt_iter.Update())
			return false;
		broadcast.BroadcastAccFlt(acc_flt);

		// branch ins flt.
		AccFltTreeUpCalculation_RunOnInsFltNUdrFlt(acc_flt, ins_, ord, broadcast);

		return true;
}

/**
 * @brief Calculate the account filter tree up from the given instrument, account, product, exchange, order and position.
 *        This function first finds the instrument, and then finds the account filter with the given account and client id.
 *        Then it updates the account filter by removing the old order and position, and adding the new order and position.
 *        Finally, it broadcasts the updated account filter. If the update fails, it returns.
 * @param clt The client id.
 * @param acc The account.
 * @param prd The product.
 * @param xchg The exchange.
 * @param ins The instrument.
 * @param ord The order pair that includes the old and new order.
 * @param pos The position pair that includes the old and new position.
 * @param broadcast The broadcast proxy to broadcast the updated account filter.
 */
void AccFltTreeUpCalculation::Run(const char *clt, const char *acc, const char *prd, const char *xchg, const char *ins, const OrdPair &ord, const PosPair &pos, 
	RMSRcdDistriProxy broadcast /*= RMSRcdDistriProxy(true)*/)
{
	//assert(!IS_NULL_OR_EMPTY(clt) && !IS_NULL_OR_EMPTY(acc));
	//assert(!IS_NULL_OR_EMPTY(prd) && !IS_NULL_OR_EMPTY(xchg) && !IS_NULL_OR_EMPTY(ins));
	//assert(ord.HasValue() || pos.HasValue());

	if(IS_NULL_OR_EMPTY(clt) || IS_NULL_OR_EMPTY(acc) || IS_NULL_OR_EMPTY(prd) || IS_NULL_OR_EMPTY(xchg) || IS_NULL_OR_EMPTY(ins) || !ord.HasValue() || !pos.HasValue() )
	{
		return;
	}

	// TODO: validate acc-ins-ord-pos relationship.

	RMS_TRANS_BEGIN;
	// ins
	Iterator<Ins> ins_iter(DBMGR_RMS->GetEngine());
	
	#ifdef PERFORMANCE_TEST1
	Timer t_obj;
	t_obj.Start();
	#endif

	//HASHKEYTYPEC key = HashHelper::GetHashKey(ins, xchg, prd);
	//if(DBMGR_RMS->InsTbl()->SelectByInsNXchgNPrd(ins_iter, InsNXchgNPrd(ins, xchg, prd), true) <= 0)
	ImdbHelper::KeyHelper keyhelper;
	ImdbHelper::KeyType key = keyhelper.GetKey(ins, xchg, prd);
	if(DBMGR_RMS->InsTbl()->SelectByHashKeyInsNXchgNPrd(ins_iter, InstrumentTable::HashKey(key), true) <= 0)
		return;
	Ins *ins_ = ins_iter.First();

	// leaf acc flt.
	Iterator<AccFlt> acc_flt_iter(DBMGR_RMS->GetEngine());
	
	#ifdef PERFORMANCE_TEST1
	{
		LOG_INFO(LOGGER, "Transaction SelectByHashKeyInsNXchgNPrd:\t%f\n", t_obj.GetElapse(false)); 
	}
	#endif

	//if(DBMGR_RMS->AccFltTbl()->SelectByAccNClt(acc_flt_iter, AccNClt(acc, clt)) <= 0)
	//key = HashHelper::GetHashKey(acc, clt);
	key = keyhelper.GetKey(acc, clt);

	if(DBMGR_RMS->AccFltTbl()->SelectByHashKeyAccNClt(acc_flt_iter, AccountFilterTable::HashKey(key)) <= 0)
		return;

	#ifdef PERFORMANCE_TEST1
	{
		LOG_INFO(LOGGER, "Transaction SelectByHashKeyAccNClt:\t%f\n", t_obj.GetElapse(false)); 
	}
	#endif

	AccFlt *acc_flt = acc_flt_iter.First();
	std::string trader = acc_flt->trader;

	OrdInfo ord_param[2];
	PosInfo pos_param[2];
	if(ord.old != NULL)
		if(!CreateOrdInfo(ord_param[0], acc_flt, ord.old))
			return;
	if(ord.new_ != NULL)
		if(!CreateOrdInfo(ord_param[1], acc_flt, ord.new_))
			return;
	if(pos.old != NULL)
		if(!CreatePosInfo(pos_param[0], acc_flt, pos.old))
			return;
	if(pos.new_ != NULL)
		if(!CreatePosInfo(pos_param[1], acc_flt, pos.new_))
			return;

	if (!UpdateAndBroadcast(acc_flt_iter, acc_flt, ins_, ord, pos, ord_param, pos_param, broadcast))
	{
		return;
	}

	// branch
	int4 cur_line = acc_flt->parent_line;
	UpdateAccountFilter(cur_line, acc_flt_iter, acc_flt, ins_,
		ord, pos, ord_param, pos_param, broadcast);
	

	// dealer
	cur_line = -1;
	Iterator<AccFlt> dealer_acc_flt_iter(DBMGR_RMS->GetEngine());
	//if(DBMGR_RMS->AccFltTbl()->SelectByAccNTrdrNClt(dealer_acc_flt_iter, AccNTrdrNClt(EMPTY_STRING, trader.c_str(), clt)) > 0)

	#ifdef PERFORMANCE_TEST1
	Timer t_obj1;
	t_obj1.Start();
	{
		LOG_INFO(LOGGER, "Transaction Begin 2: %f\n", t_obj1.GetElapse(false)); 
	}
	#endif
	//key = HashHelper::GetHashKey(EMPTY_STRING, trader.c_str(), clt);
	key = keyhelper.GetKey(EMPTY_STRING, trader.c_str(), clt);
	if(DBMGR_RMS->AccFltTbl()->SelectByHashKeyAccNTrdrNClt(dealer_acc_flt_iter, AccountFilterTable::HashKey(key)) > 0)
	{
		cur_line = dealer_acc_flt_iter.First()->line;
	}

	#ifdef PERFORMANCE_TEST1
	{
		LOG_INFO(LOGGER, "Transaction End 2: %f\n", t_obj1.GetElapse(false)); 
	}
	#endif

	UpdateAccountFilter(cur_line, acc_flt_iter, acc_flt, ins_,
		ord, pos, ord_param, pos_param, broadcast);

	RMS_TRANS_END;
}

// --------------------------------------------------------------------------------------------------------------------------------------------------------------------