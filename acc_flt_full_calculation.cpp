#include "common.h"
#include "rms_base.h"
#include "rms_imdb_mgr.h"
#include "formula.h"
#include "ord_match_calculation.h"
#include "acc_flt_tree_up_calculation.h"
#include "acc_flt_full_calculation.h"



/**
 * \brief Recalculate the given account filter and all the positions and orders below it in the tree.
 *
 * This function will recalculate the given account filter and all the positions and orders below it in the tree.
 * If recursive is true, this function will also trigger the recalculation of all the positions and orders below it in the tree.
 *
 * \param client_id The client id.
 * \param account The account.
 * \param recursive Whether to recalculate all the positions and orders below it in the tree.
 * \param broadcast The distribution proxy to broadcast the changed records.
 * \param init Whether this is the first time to calculate the account filter.
 * \param full_or_delta_import Whether this is a full or delta import.
 *
 * \return true if success, false if not.
 */
bool AccFltFullCalculation::Run(const char *client_id, const char *account, bool recursive, RMSRcdDistriProxy broadcast, bool init, bool full_or_delta_import)
{
	//assert(!IS_NULL_OR_EMPTY(client_id) && !IS_NULL_OR_EMPTY(account));

	if( IS_NULL_OR_EMPTY(client_id) || IS_NULL_OR_EMPTY(account) )
	{
		return false;
	}

	RMS_TRANS_BEGIN;
	Iterator<AccFlt> iter(DBMGR_RMS->GetEngine());

	//HASHKEYTYPEC key = HashHelper::GetHashKey(account, client_id);
	ImdbHelper::KeyHelper keyhelper;
	ImdbHelper::KeyType key = keyhelper.GetKey(account, client_id);

	if(DBMGR_RMS->AccFltTbl()->SelectByHashKeyAccNClt(iter, key) <= 0)
	{
		RMSLogError(ACC_FLT_NOT_FOUND, EMPTY_STRING, client_id, account);
		return false;
	}

	AccFlt *acc_flt = iter.First();
	LOG_DEBUG(LOGGER, "recursive:%s,account:%s,init:%s\n", recursive ? "true" : "false", account, init ? "true":"false");
	if(recursive)
	{
		Iterator<Pos> pos_iter(DBMGR_RMS->GetEngine());
		//if(DBMGR_RMS->PosTbl()->SelectByAccNClt(pos_iter, AccNClt(acc_flt->account, acc_flt->client_id)) > 0)
		//HASHKEYTYPEC Searchkey = HashHelper::GetHashKey(acc_flt->account, acc_flt->client_id);

		ImdbHelper::KeyHelper keyhelper;
		ImdbHelper::KeyType Searchkey = keyhelper.GetKey(acc_flt->account, acc_flt->client_id);

		if(DBMGR_RMS->PosTbl()->SelectByHashKeyAccNClt(pos_iter, Searchkey) > 0)
		{
			for(Pos *pos = pos_iter.First(); pos != NULL; pos = pos_iter.Next())
			{
				Iterator<Ins> ins_iter(DBMGR_RMS->GetEngine());

				//HASHKEYTYPEC key = HashHelper::GetHashKey(pos->instrument, pos->exchange, pos->product);
				ImdbHelper::KeyHelper keyhelper;
				ImdbHelper::KeyType key = keyhelper.GetKey(pos->instrument, pos->exchange, pos->product);
				//if(DBMGR_RMS->InsTbl()->SelectByInsNXchgNPrd(ins_iter, InsNXchgNPrd(pos->instrument, pos->exchange, pos->product), true) <= 0)
				if(DBMGR_RMS->InsTbl()->SelectByHashKeyInsNXchgNPrd(ins_iter, InstrumentTable::HashKey(key), true)  <= 0)
				{
					PosFormula::Reset(pos);
					RMSLogError(CALC_INVALID_INS_REF, pos->product, pos->exchange, pos->instrument);
					continue;
				}

				Iterator<InsFlt> leaf_ins_flt_iter(DBMGR_RMS->GetEngine());
				if(DBMGR_RMS->SelectLeafInsFlt(leaf_ins_flt_iter, acc_flt->line, pos->product, pos->exchange, pos->instrument, true) <= 0)
				{
					PosFormula::Reset(pos);
					RMSLogError(CALC_INVALID_INS_FLT_REF, acc_flt->line, pos->product, pos->exchange, pos->instrument);
					continue;
				}
				Ins *ins = ins_iter.First();
				InsFlt *ins_flt = leaf_ins_flt_iter.First();
				PosFormula::Calculate(pos, *acc_flt, *ins_flt, *ins);
				if(!pos_iter.Update())
				{
					RMSLogError(POS_UPDATE_FAILURE, pos->position_id);
					return false;
				}
				broadcast.BroadcastPos(pos);
			}
		}

		Iterator<Ord> ord_iter(DBMGR_RMS->GetEngine());
		
		//HASHKEYTYPEC Searchkey = HashHelper::GetHashKey(acc_flt->account, acc_flt->client_id);
		
		//if(DBMGR_RMS->OrdTbl()->SelectByAccNClt(ord_iter, AccNClt(acc_flt->account, acc_flt->client_id)) > 0)
		if(DBMGR_RMS->OrdTbl()->SelectByHashKeyAccNClt(ord_iter, Searchkey) > 0)
		{
			for(Ord *ord = ord_iter.First(); ord != NULL; ord = ord_iter.Next())
			{
				Iterator<Ins> ins_iter(DBMGR_RMS->GetEngine());

				#ifdef PERFORMANCE_TEST1
				Timer t_obj_2;
				t_obj_2.Start();
				{
					LOG_INFO(LOGGER, "Transaction Begin 3:  %f\n", t_obj_2.GetElapse(false)); 
				}
				#endif

				//HASHKEYTYPEC key = HashHelper::GetHashKey(ord->instrument, ord->exchange, ord->product);
				ImdbHelper::KeyHelper keyhelper;
				ImdbHelper::KeyType key = keyhelper.GetKey(ord->instrument, ord->exchange, ord->product);
				//if(DBMGR_RMS->InsTbl()->SelectByInsNXchgNPrd(ins_iter, InsNXchgNPrd(ord->instrument, ord->exchange, ord->product), true) <= 0)
				if(DBMGR_RMS->InsTbl()->SelectByHashKeyInsNXchgNPrd(ins_iter, InstrumentTable::HashKey(key), true)  <= 0)
				{
					RMSLogError(CALC_INVALID_INS_REF, ord->product, ord->exchange, ord->instrument);
					continue;
				}
				
				#ifdef PERFORMANCE_TEST1
				{
					LOG_INFO(LOGGER, "Transaction End 3:  %f\n", t_obj_2.GetElapse(false)); 
				}
				#endif

				Iterator<InsFlt> leaf_ins_flt_iter(DBMGR_RMS->GetEngine());
				if(DBMGR_RMS->SelectLeafInsFlt(leaf_ins_flt_iter, acc_flt->line, ord->product, ord->exchange, ord->instrument, true) <= 0)
				{
					RMSLogError(CALC_INVALID_INS_FLT_REF, acc_flt->line, ord->product, ord->exchange, ord->instrument);
					continue;
				}

				if(!ord_iter.Update())
				{
					RMSLogError(ORD_UPDATE_FAILURE, ord->order_id);
					return false;
				}

				OrdMatchCalculation::Run(acc_flt, ord, broadcast);
			}
		}

		AccFltPair acc_flt_pair(true, acc_flt);
		AccFltFormula::FullCalculateUsingOrderAndPosition(acc_flt, ord_iter, pos_iter);
		if(!iter.Update())
		{
			RMSLogError(ACC_FLT_UPDATE_FAILURE, EMPTY_STRING, client_id, acc_flt);
			return false;
		}
		broadcast.BroadcastAccFlt(acc_flt);

		AccFltTreeUpCalculation::Run(acc_flt_pair, InsFltPair(), broadcast);
	}
	else // not recursive
	{
		LOG_DEBUG(LOGGER,"Before FullCalculate init:%s,full_or_delta_import:%s\n",init?"true":"false", full_or_delta_import?"full":"delta");
		AccFltFormula::FullCalculate(acc_flt,init, full_or_delta_import);
		if(!iter.Update())
		{
			RMSLogError(ACC_FLT_UPDATE_FAILURE, EMPTY_STRING, client_id, acc_flt);
			return false;
		}
		broadcast.BroadcastAccFlt(acc_flt);
	}

	RMS_TRANS_END;
	return true;
}

/**
 * This function will calculate the account filter's value and broadcast it, if account is a trader, it will also calculate its dealer value and broadcast it.
 * @param client_id The client id.
 * @param account The account.
 * @param trader The trader.
 * @param recursive Whether to do recursive calculation.
 * @param broadcast The broadcast proxy.
 * @param init Whether to init the account filter's value.
 * @param full_or_delta_import Whether it is a full import or delta import.
 * @return Whether the calculation is successful.
 */
bool AccFltFullCalculation::Run(const char *client_id, const char *account, const char *trader, bool recursive , RMSRcdDistriProxy broadcast, bool init, bool full_or_delta_import)
{
	if(client_id == NULL)
		client_id = EMPTY_STRING;
	if(account == NULL)
		account = EMPTY_STRING;
	if(trader == NULL)
		trader = EMPTY_STRING;
	
	if(AccFlt::IsAccount(account) || AccFlt::IsFolder(account, trader))
		return Run(client_id, account, recursive, broadcast, init, full_or_delta_import);

	if(AccFlt::IsTrader(account, trader))
	{
		RMS_TRANS_BEGIN;
		Iterator<AccFlt> dealer_iter(DBMGR_RMS->GetEngine());
		//if(DBMGR_RMS->AccFltTbl()->SelectByAccNTrdrNClt(dealer_iter, AccNTrdrNClt(account, trader, client_id)) <= 0)
		//HASHKEYTYPEC key = HashHelper::GetHashKey(account, trader, client_id);	
		ImdbHelper::KeyHelper keyhelper;
		ImdbHelper::KeyType key = keyhelper.GetKey(account, trader, client_id);	
		if(DBMGR_RMS->AccFltTbl()->SelectByHashKeyAccNTrdrNClt(dealer_iter, 
			AccountFilterTable::HashKey(key)) <= 0)
		{
			RMSLogError(ACC_FLT_NOT_FOUND, trader, client_id, account);
			return false;
		}
		AccFlt *dealer = dealer_iter.First();
		AccFltFormula::Reset(dealer);
		Iterator<AccFlt> acc_flt_iter(DBMGR_RMS->GetEngine());
		DBMGR_RMS->AccFltTbl()->SelectByTrdr(acc_flt_iter, dbStringParam(trader), true);
		for(AccFlt *acc_flt = acc_flt_iter.First(); acc_flt != NULL; acc_flt = acc_flt_iter.Next())
		{
			if(strcmp(acc_flt->account,"") != 0)
				AccFltFormula::AddChildValue(dealer, acc_flt);
		}

		if(!dealer_iter.Update())
		{
			RMSLogError(ACC_FLT_UPDATE_FAILURE, EMPTY_STRING, client_id, account);
			return false;
		}
		broadcast.BroadcastAccFlt(dealer);

		
		Iterator<AccFlt> parent_iter(DBMGR_RMS->GetEngine());

		if(DBMGR_RMS->AccFltTbl()->SelectByLine(parent_iter, dbInt4Param(dealer->parent_line)) > 0 )
		{
			AccFlt *parent = parent_iter.First();
			AccFltFormula::AddChildValue(parent, dealer);

			if(!parent_iter.Update())
			{
				//RMSLogError(ACC_FLT_UPDATE_FAILURE, EMPTY_STRING, client_id, account);
			}
			broadcast.BroadcastAccFlt(parent);
		}

		RMS_TRANS_END;
	}
	else
	{
		RMSLogError(ACC_FLT_NOT_FOUND, trader, client_id, account);
		return false;
	}
	return true;
}


/**
 * This function will reset the account filter's value to 0 and broadcast it.
 * @param path The path of the account filter.
 * @return Whether the reset is successful.
 */
bool AccFltFullCalculation::ResetAcctFilter(const char *path)
{
	if(path == NULL)
		return false;
	
	RMS_TRANS_BEGIN;
	Iterator<AccFlt> dealer_iter(DBMGR_RMS->GetEngine());
	if(DBMGR_RMS->AccFltTbl()->SelectByPath(dealer_iter, dbStringParam(path), true) <= 0)
	{
		return false;
	}

	AccFlt *dealer = dealer_iter.First();
	AccFltFormula::Reset(dealer);

	RMS_TRANS_END;
	
	return true;
}

/**
 * This function will recalculate the account filter group and broadcast it.
 * @param path The path of the account filter group.
 * @param broadcast The broadcast proxy to broadcast the updated account filter group.
 * @return Whether the calculation is successful.
 */
bool AccFltFullCalculation::ReCalculateGroup(const char *path, RMSRcdDistriProxy broadcast)
{
	if(path == NULL)
		return false;
		
	RMS_TRANS_BEGIN;
	Iterator<AccFlt> db_iter(DBMGR_RMS->GetEngine());
	if(DBMGR_RMS->AccFltTbl()->SelectByPath(db_iter, dbStringParam(path), false) <= 0)
	{
		return false;
	}

	AccFlt *acc_flt = db_iter.First();
	AccFltFormula::FullCalculate(acc_flt);
	db_iter.Update();
	broadcast.BroadcastAccFlt(acc_flt);

	RMS_TRANS_END;
	
	return true;
}


// -----------------------------------------------------------------------------------------------------------------------------------------------------