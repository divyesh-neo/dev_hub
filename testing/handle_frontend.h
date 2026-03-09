// // To handle Frontend Events
// void HFTStrategyEngine::handle_frontend_event()
// {

//     // ============================================================
//     // STEP 1: Receive all available data into ring buffer
//     // ============================================================
//     while (true)
//     {
//         size_t space = frontend_rx_buffer.contiguous_write_space();

//         if (space == 0) [[unlikely]]
//         {
//             LOG_FILE(module, "CRITICAL: Frontend RX buffer full");
//             LOG_LIVE(module, "CRITICAL: Frontend RX buffer full - possible protocol error");
//             // Buffer full shouldn't happen in normal operation
//             // You might want to reset connection here
//             break;
//         }

//         ssize_t bytes = recv(
//             socketManager.getFrontendClientSocket(),
//             frontend_rx_buffer.write_ptr(),
//             space,
//             0 // Non-blocking socket, no MSG_DONTWAIT needed
//         );

//         if (bytes < 0) [[unlikely]]
//         {
//             if (errno == EAGAIN || errno == EWOULDBLOCK)
//             {
//                 // No more data available - this is NORMAL
//                 break;
//             }
//             else
//             {
//                 perror("recv frontend");
//                 LOG_FILE(module, "Frontend recv error: " + std::string(strerror(errno)));
//                 break;
//             }
//         }

//         if (bytes == 0) [[unlikely]]
//         {
//             // Frontend disconnected
//             LOG_COUT("Frontend Disconnected\n");
//             LOG_FILE(module, "Frontend Disconnected");
//             LOG_LIVE(module, "Frontend Disconnected");

//             // Stop all active portfolios
//             for (int i = 0; i < MAX_PORTFOLIOS; i++)
//             {
//                 if (portfolio_initialized[i])
//                 {
//                     LOG_FILE(module, "Doing Stop for pf id:" + std::to_string(i));
//                     auto &portfolio = portfolios[i];
//                     if (!portfolio.is_active)
//                         continue;

//                     if (portfolio.is_iter_over)
//                     {
//                         portfolio.is_active = false;
//                     }
//                     else
//                     {
//                         portfolio.stop_requested = true;
//                     }
//                     push_portfolio(portfolio);
//                 }
//             }

//             socketManager.setFrontendClientSocket(-1);
//             LOG_FILE(module, "Set frontend client socket as -1: " +
//                                  std::to_string(socketManager.getFrontendClientSocket()));
//             LOG_LIVE(module, "Set frontend client socket as -1: " +
//                                  std::to_string(socketManager.getFrontendClientSocket()));

//             // Reset buffer for clean reconnection
//             frontend_rx_buffer.reset();
//             return;
//         }

//         // Successfully received bytes - commit to buffer
//         frontend_rx_buffer.commit_write(bytes);

//         LOG_FILE(module, "Received " + std::to_string(bytes) +
//                              " bytes from frontend, buffer has " +
//                              std::to_string(frontend_rx_buffer.available()) + " bytes");
//     }

//     // ============================================================
//     // STEP 2: Process all complete messages (ZERO copies!)
//     // ============================================================
//     while (frontend_rx_buffer.available() >= sizeof(FrontendMessage))
//     {
//         FrontendMessage msg;

//         // Try zero-copy peek first (common case - no wrap)
//         const FrontendMessage *msg_ptr = frontend_rx_buffer.peek();

//         if (msg_ptr) [[likely]]
//         {
//             // FAST PATH: Direct pointer access, zero copy!
//             msg = *msg_ptr;
//         }
//         else [[unlikely]]
//         {
//             // SLOW PATH: Message spans wrap point
//             if (!frontend_rx_buffer.read_wrapped(msg))
//             {
//                 // Incomplete message, wait for more data
//                 LOG_FILE(module, "Incomplete message in buffer, waiting for more data");
//                 break;
//             }
//         }

//         // Message is complete and valid - consume it from buffer
//         frontend_rx_buffer.consume(sizeof(FrontendMessage));

//         // Log the received message
//         LOG_FILE(module, "Processing message type: " +
//                              std::to_string(static_cast<int>(msg.msg_type)));

//         // Push to logs
//         push_logs(false, uint8_t(msg.msg_type));

//         switch (msg.msg_type)
//         {

//         case FrontendMessageType::Run:
//         {
//             uint16_t pf_id = msg.portfolio_id;

//             LOG_COUT("Run came from fs :" << pf_id);
//             LOG_LIVE(module,"Run came from fs :" + std::to_string(pf_id));
//             // last_pf_id++;
//             // if(last_pf_id!=pf_id)
//             // {
//             //     LOG_COUT
//             // }

//             // Check if already exists
//             bool already_exists = portfolio_initialized[pf_id];
//             Portfolio &s = portfolios[pf_id];

//             if (!already_exists)
//             {
//                 s = Portfolio(); // Only zero/init on first creation
//                 s.portfolio_id = pf_id;
//                 s.kind = msg.add.strategy_kind;
//                 s.leg_count = msg.add.leg_count;
//             }
//             else
//             {
//                 LOG_FILE(module, "Portfolio already exists. Updating parameters only.");
//                 s.kind = msg.add.strategy_kind;
//                 s.leg_count = msg.add.leg_count;
//             }

//             std::memcpy(s.legs, msg.add.legs, sizeof(s.legs));

//             for (int i = 0; i < s.leg_count; i++)
//             {

//                 token_to_portfolios[s.legs[i].symbol_token].insert(pf_id);
//                 stream_to_sequence[s.legs[i].stream].portfolio_ids.insert(pf_id);
//                 LOG_FILE(module, "Token coming from frontend: " + std::to_string(msg.add.legs[i].symbol_token) + " For pf id:" + std::to_string(pf_id) + " With stream:" + std::to_string(static_cast<int>(s.legs[i].stream)));
//                 LOG_LIVE(module, "Token coming from frontend: " + std::to_string(msg.add.legs[i].symbol_token) + " For pf id:" + std::to_string(pf_id) + " With stream:" + std::to_string(static_cast<int>(s.legs[i].stream)));
//             }

            

//             s.updated_tick = false;
//             s.is_active = true;
//             s.terminate = false;
//             s.stop_requested = false;
//             s.is_iter_over = true;

//             switch (s.kind)
//             {
//             case StrategyKind::CONREV_IOC:
//             {

//                 auto &conrev_params = s.params.conrev;
//                 conrev_params.portfolio_id = pf_id;
//                 conrev_params.max_lots = msg.add.params.CONREV_IOC.max_lots;
//                 LOG_FILE(module, "sol:" + std::to_string(msg.add.params.CONREV_IOC.sol) + ", maxlots" + std::to_string(msg.add.params.CONREV_IOC.max_lots));
//                 conrev_params.sol = msg.add.params.CONREV_IOC.sol;
//                 conrev_params.con_flag = msg.add.params.CONREV_IOC.con_flag;
//                 LOG_FILE(module, "con flag: " + std::to_string(msg.add.params.CONREV_IOC.con_flag));

//                 conrev_params.spread = msg.add.params.CONREV_IOC.spread;

//                 LOG_FILE(module,
//                          "ConRev Order Data → Portfolio ID: " + std::to_string(pf_id) +
//                              ", Fut Token: " + std::to_string(s.legs[0].symbol_token) +
//                              ", Call Token: " + std::to_string(s.legs[1].symbol_token) +
//                              ", Put Token: " + std::to_string(s.legs[2].symbol_token) +
//                              ", Strike Price: " + std::to_string(s.legs[1].strike_price));

//                 s.order_data.conrev.portfolio_id = pf_id;
//                 s.order_data.conrev.fut_token = s.legs[0].symbol_token;
//                 s.order_data.conrev.call_token = s.legs[1].symbol_token;
//                 s.order_data.conrev.put_token = s.legs[2].symbol_token;
//                 s.order_data.conrev.strike_price = s.legs[1].strike_price;

//                 break;
//             }
//             case StrategyKind::CONREV_BID:
//             {

//                 auto &bidding_params = s.params.three_leg_bidding;
//                 bidding_params.portfolio_id = pf_id;
//                 auto &bidding_order_data = s.order_data.three_leg_bidding;
//                 bidding_order_data.portfolio_id = pf_id;
//                 bidding_params.max_lots = msg.add.params.CONREV_BID.max_lots;
//                 bidding_params.sol = msg.add.params.CONREV_BID.sol;
//                 bidding_params.con_flag = msg.add.params.CONREV_BID.con_flag;
//                 bidding_params.spread = msg.add.params.CONREV_BID.spread;

//                 bidding_params.is_opportunity = msg.add.params.CONREV_BID.opp_check;
//                 bidding_params.leg1_spread_threshold = msg.add.params.CONREV_BID.diff;
//                 bidding_params.legs2_timeout_us = msg.add.params.CONREV_BID.timer;
//                 bidding_params.legs3_timeout_us = msg.add.params.CONREV_BID.timer;
//                 if (!already_exists)
//                 {
//                     bidding_order_data.achieved_spread = 0;
//                     bidding_order_data.traded_qty = 0;
//                 }

//                 bidding_order_data.strike_price =
//                     (s.legs[0].leg_type == LegType::Call || s.legs[0].leg_type == LegType::Put)
//                         ? s.legs[0].strike_price
//                         : s.legs[1].strike_price;
//                 bidding_order_data.new_max = 0;
//                 bidding_order_data.limit_new_max = 200000;
//                 bidding_order_data.mod_max = 0;
//                 bidding_order_data.limit_mod_max = 200000;
//                 bidding_order_data.state = ThreeLegBiddingState::IDLE;

//                 LOG_FILE(module, "traded qty:" + std::to_string(s.order_data.three_leg_bidding.traded_qty));
//                 LOG_FILE(module, "max lots:" + std::to_string(bidding_params.max_lots));
//                 LOG_FILE(module, " sol:" + std::to_string(bidding_params.sol));

//                 LOG_FILE(module,
//                          "ConRev Bidding Order Data → Portfolio ID: " + std::to_string(pf_id) +
//                              ", Token1: " + std::to_string(s.legs[0].symbol_token) +
//                              ", strike_price: " + std::to_string(s.legs[0].strike_price) +
//                              ", strike_price: " + std::to_string(s.legs[1].strike_price) +
//                              ", strike_price: " + std::to_string(s.legs[2].strike_price) +
//                              ", type: " + std::to_string(static_cast<int>(s.legs[0].leg_type)) +
//                              ", Token2: " + std::to_string(s.legs[1].symbol_token) +
//                              ", type: " + std::to_string(static_cast<int>(s.legs[1].leg_type)) +
//                              ", Token3: " + std::to_string(s.legs[2].symbol_token) +
//                              ", type: " + std::to_string(static_cast<int>(s.legs[2].leg_type)) +
//                              ", Strike Price: " + std::to_string(bidding_order_data.strike_price));
//                 break;
//             }
//             case StrategyKind::BOX_1_1_1_1:
//             {

//                 LOG_FILE(module, "msg.add.params.BOX_1_1_1_1.max_lots: " + std::to_string(msg.add.params.BOX_1_1_1_1.maxLots) +
//                                      " msg.add.params.BOX_1_1_1_1.sol: " + std::to_string(msg.add.params.BOX_1_1_1_1.sol) +
//                                      " msg.add.params.BOX_1_1_1_1.entry_leg: " + std::to_string(msg.add.params.BOX_1_1_1_1.entry_leg) +
//                                      " msg.add.params.BOX_1_1_1_1.TimeoutUs: " + std::to_string(msg.add.params.BOX_1_1_1_1.TimeoutUs) +
//                                      " msg.add.params.BOX_1_1_1_1.price_difference: " + std::to_string(msg.add.params.BOX_1_1_1_1.priceDifference) +
//                                      " msg.add.params.BOX_1_1_1_1.leg1SpreadThreshold: " + std::to_string(msg.add.params.BOX_1_1_1_1.leg1SpreadThreshold) +
//                                      " msg.add.params.BOX_1_1_1_1.flipBoxEnabled: " + std::to_string(msg.add.params.BOX_1_1_1_1.flipBoxEnabled));

//                 LOG_FILE(module, "Box Bidding Run came from frontend");
//                 auto &bidding_params = s.params.box_bidding;
//                 bidding_params.portfolio_id = pf_id;
//                 bidding_params.max_lots = msg.add.params.BOX_1_1_1_1.maxLots;
//                 bidding_params.sol = msg.add.params.BOX_1_1_1_1.sol;
//                 bidding_params.flip_box_enabled = msg.add.params.BOX_1_1_1_1.flipBoxEnabled;
//                 bidding_params.price_difference = msg.add.params.BOX_1_1_1_1.priceDifference;
//                 if (bidding_params.flip_box_enabled)
//                     bidding_params.flip_price_difference = msg.add.params.BOX_1_1_1_1.priceDifference;

//                 auto &order_data = s.order_data.box_bidding;
//                 order_data.portfolio_id = pf_id;

//                 // initializing tokens
//                 order_data.itm_call_token = msg.add.legs[0].symbol_token;
//                 order_data.otm_put_token = msg.add.legs[1].symbol_token;
//                 order_data.otm_call_token = msg.add.legs[2].symbol_token;
//                 order_data.itm_put_token = msg.add.legs[3].symbol_token;

//                 bidding_params.is_opportunity = msg.add.params.BOX_1_1_1_1.isOpportunity;
//                 bidding_params.leg1_spread_threshold = msg.add.params.BOX_1_1_1_1.leg1SpreadThreshold;
//                 bidding_params.leg1_timeout_us = msg.add.params.BOX_1_1_1_1.TimeoutUs;
//                 bidding_params.legs2_timeout_us = msg.add.params.BOX_1_1_1_1.TimeoutUs;
//                 bidding_params.legs3_timeout_us = msg.add.params.BOX_1_1_1_1.TimeoutUs;
//                 bidding_params.legs4_timeout_us = msg.add.params.BOX_1_1_1_1.TimeoutUs;

//                 LOG_FILE(module, "leg1_timeout_us: " + std::to_string(bidding_params.leg1_timeout_us) + " " + std::to_string(bidding_params.leg1_timeout_us) + " " + std::to_string(bidding_params.leg1_timeout_us) + " " + std::to_string(bidding_params.leg1_timeout_us));

//                 bidding_params.entry_leg = msg.add.params.BOX_1_1_1_1.entry_leg;

//                 uint32_t strike_lower = -1, strike_higher = -1;
//                 LegData leg[4];
//                 for (auto itr : s.legs)
//                 {
//                     if (strike_lower == -1)
//                     {
//                         strike_lower = itr.strike_price;
//                     }
//                     else if (strike_lower != itr.strike_price)
//                     {
//                         strike_higher = itr.strike_price;
//                     }
//                 }

//                 if (strike_lower > strike_higher)
//                 {
//                     std::swap(strike_higher, strike_lower);
//                 }

//                 BoxBiddingLegs entry_leg;
//                 short entry_leg_count = 0;
//                 for (auto itr : s.legs)
//                 {
//                     entry_leg_count++;
//                     if (itr.strike_price == strike_lower)
//                     {
//                         if (itr.leg_type == LegType::Call)
//                         {
//                             if (entry_leg_count == bidding_params.entry_leg)
//                                 entry_leg = BoxBiddingLegs::ITM_CALL;
//                             order_data.itm_call_token = msg.add.legs[entry_leg_count - 1].symbol_token;
//                             leg[0] = itr;
//                         }
//                         else if (itr.leg_type == LegType::Put)
//                         {
//                             if (entry_leg_count == bidding_params.entry_leg)
//                                 entry_leg = BoxBiddingLegs::OTM_PUT;
//                             order_data.otm_put_token = msg.add.legs[entry_leg_count - 1].symbol_token;
//                             leg[1] = itr;
//                         }
//                         else
//                         {
//                             LOG_FILE("Run", "Wrong leg type while passing");
//                         }
//                     }
//                     else if (itr.strike_price == strike_higher)
//                     {
//                         if (itr.leg_type == LegType::Call)
//                         {
//                             if (entry_leg_count == bidding_params.entry_leg)
//                                 entry_leg = BoxBiddingLegs::OTM_CALL;
//                             order_data.otm_call_token = msg.add.legs[entry_leg_count - 1].symbol_token;
//                             leg[2] = itr;
//                         }
//                         else if (itr.leg_type == LegType::Put)
//                         {
//                             if (entry_leg_count == bidding_params.entry_leg)
//                                 entry_leg = BoxBiddingLegs::ITM_PUT;
//                             order_data.itm_put_token = msg.add.legs[entry_leg_count - 1].symbol_token;
//                             leg[3] = itr;
//                         }
//                         else
//                         {
//                             LOG_FILE("Run", "Wrong leg type while passing");
//                         }
//                     }
//                     else
//                     {
//                         LOG_FILE("Run", "Unknown strike price while parsing Box Bidding: " + std::to_string(itr.strike_price));
//                     }
//                 }

//                 memcpy(s.legs, leg, 4 * sizeof(LegData));

//                 switch (entry_leg)
//                 {
//                 case BoxBiddingLegs::ITM_CALL:
//                 {
//                     bidding_params.entry_leg = 1;
//                     order_data.entry_leg = 1;
//                     break;
//                 }
//                 case BoxBiddingLegs::OTM_PUT:
//                 {
//                     bidding_params.entry_leg = 2;
//                     order_data.entry_leg = 2;
//                     break;
//                 }
//                 case BoxBiddingLegs::OTM_CALL:
//                 {
//                     bidding_params.entry_leg = 3;
//                     order_data.entry_leg = 3;
//                     break;
//                 }
//                 case BoxBiddingLegs::ITM_PUT:
//                 {
//                     bidding_params.entry_leg = 4;
//                     order_data.entry_leg = 4;
//                     break;
//                 }
//                 default:
//                 {
//                     LOG_FILE(module, "Wrong BoxBiddingLeg while checking for entry leg in run for pfid: " + std::to_string(pf_id));
//                 }
//                 }

//                 // set strike price here only
//                 order_data.strike_diff = strike_higher - strike_lower;
//                 // LOG_COUT("strike_diff: " << order_data.strike_diff);

//                 switch (entry_leg)
//                 {
//                 case BoxBiddingLegs::ITM_CALL:
//                 {
//                     // LOG_COUT("Leg1 is entry leg");
//                     order_data.leg1 = BoxBiddingLegs::ITM_CALL;
//                     order_data.leg2 = BoxBiddingLegs::OTM_PUT;
//                     order_data.leg3 = BoxBiddingLegs::OTM_CALL;
//                     order_data.leg4 = BoxBiddingLegs::ITM_PUT;
//                     break;
//                 }
//                 case BoxBiddingLegs::OTM_PUT:
//                 {
//                     // LOG_COUT("Leg2 is entry leg");
//                     std::swap(s.legs[0], s.legs[1]);
//                     order_data.leg1 = BoxBiddingLegs::OTM_PUT;
//                     order_data.leg2 = BoxBiddingLegs::ITM_CALL;
//                     order_data.leg3 = BoxBiddingLegs::OTM_CALL;
//                     order_data.leg4 = BoxBiddingLegs::ITM_PUT;
//                     break;
//                 }
//                 case BoxBiddingLegs::OTM_CALL:
//                 {
//                     // LOG_COUT("Leg3 is entry leg");
//                     std::swap(s.legs[0], s.legs[2]);
//                     order_data.leg1 = BoxBiddingLegs::OTM_CALL;
//                     order_data.leg2 = BoxBiddingLegs::OTM_PUT;
//                     order_data.leg3 = BoxBiddingLegs::ITM_CALL;
//                     order_data.leg4 = BoxBiddingLegs::ITM_PUT;
//                     break;
//                 }
//                 case BoxBiddingLegs::ITM_PUT:
//                 {
//                     // LOG_COUT("Leg4 is entry leg");
//                     std::swap(s.legs[0], s.legs[3]);
//                     order_data.leg1 = BoxBiddingLegs::ITM_PUT;
//                     order_data.leg2 = BoxBiddingLegs::OTM_PUT;
//                     order_data.leg3 = BoxBiddingLegs::OTM_CALL;
//                     order_data.leg4 = BoxBiddingLegs::ITM_CALL;
//                     break;
//                 }
//                 default:
//                 {
//                     LOG_COUT("wrong leg came");
//                     break;
//                 }
//                 }

//                 short leg_count = 0;
//                 for (auto itr : s.legs)
//                 {
//                     std::cout << "leg " << leg_count++ << '\n';
//                     std::cout << "Lot size: " << itr.lot_size << " strike price: " << itr.strike_price << " symbol token: " << itr.symbol_token << '\n';
//                 }

//                 break;
//             }
//             case StrategyKind::BOX_2_1_1:
//             {
//                 auto &box_params = s.params.box_ioc;
//                 auto &box_order_data = s.order_data.box_ioc;
//                 box_params.portfolio_id = pf_id;
//                 box_order_data.portfolio_id = pf_id;
//                 box_params.max_lots = msg.add.params.BOX_2_1_1.max_lots;
//                 box_params.sol = msg.add.params.BOX_2_1_1.sol;
//                 box_params.is_flip_box = msg.add.params.BOX_2_1_1.flipBoxEnabled;
//                 box_order_data.is_flip_box = msg.add.params.BOX_2_1_1.flipBoxEnabled;

//                 box_params.price_difference = msg.add.params.BOX_2_1_1.priceDifference;
//                 box_params.timer_ms = msg.add.params.BOX_2_1_1.coverLegsTimeoutUs;

//                 uint32_t min_strike = std::min({s.legs[0].strike_price, s.legs[1].strike_price, s.legs[2].strike_price, s.legs[3].strike_price});
//                 uint32_t max_strike = std::max({s.legs[0].strike_price, s.legs[1].strike_price, s.legs[2].strike_price, s.legs[3].strike_price});

//                 // Now assign tokens based on box type
//                 for (int i = 0; i < 4; i++)
//                 {
//                     if (s.legs[i].leg_type == LegType::Call)
//                     {
//                         if (s.legs[i].strike_price == min_strike)
//                         {
//                             box_params.call_itm_token = s.legs[i].symbol_token;
//                         }
//                         else
//                         {
//                             box_params.call_otm_token = s.legs[i].symbol_token;
//                         }
//                     }
//                     else
//                     {
//                         if (s.legs[i].strike_price == min_strike)
//                         {
//                             box_params.put_otm_token = s.legs[i].symbol_token;
//                         }
//                         else
//                         {
//                             box_params.put_itm_token = s.legs[i].symbol_token;
//                         }
//                     }
//                 }

//                 box_order_data.strike_difference = max_strike - min_strike;

//                 if (!already_exists)
//                 {
//                     box_order_data.traded_qty = 0;
//                 }

//                 box_order_data.state = BoxIocStrategyState::IDLE;
//                 LOG_FILE(module, "traded qty:" + std::to_string(s.order_data.three_leg_bidding.traded_qty));

//                 LOG_FILE(module, "BoxIocStrategyParams:");
//                 LOG_FILE(module, "  call_itm_token: " + std::to_string(box_params.call_itm_token));
//                 LOG_FILE(module, "  put_otm_token: " + std::to_string(box_params.put_otm_token));
//                 LOG_FILE(module, "  call_otm_token: " + std::to_string(box_params.call_otm_token));
//                 LOG_FILE(module, "  put_itm_token: " + std::to_string(box_params.put_itm_token));
//                 LOG_FILE(module, "  price_difference: " + std::to_string(box_params.price_difference));
//                 LOG_FILE(module, "  is_flip_box: " + std::string(box_params.is_flip_box ? "true" : "false"));
//                 LOG_FILE(module, "  max_lots: " + std::to_string(box_params.max_lots));
//                 LOG_FILE(module, "  sol: " + std::to_string(box_params.sol));
//                 LOG_FILE(module, "  timer_ms: " + std::to_string(box_params.timer_ms));
//                 LOG_FILE(module, "  strike diff: " + std::to_string(box_order_data.strike_difference));
//                 break;
//             }

//             default:
//                 LOG_COUT("Unknown strategy kind in Add message");
//                 LOG_LIVE(module, "Unknown strategy kind in Add message");
//                 break;
//             }

//             // Mark as initialized
//             if (!already_exists)
//             {
//                 portfolio_initialized[pf_id] = true;
//             }
//             else
//             {
//                 // LOG_COUT("Updated existing portfolio id: " << pf_id);
//             }

//             // Send ACK to frontend
//             FrontendMessage ack_msg{};
//             ack_msg.msg_type = FrontendMessageType::RunAck;
//             ack_msg.portfolio_id = pf_id;
//             LOG_FILE(module, "Sending to frontend13");
//             if (socketManager.getFrontendClientSocket() != -1)
//             {
//                 LOG_FILE(module, "Sending to frontend13 run ack with size of bytes sending: " + std::to_string(sizeof(ack_msg)));
//                 send(socketManager.getFrontendClientSocket(), &ack_msg, sizeof(ack_msg), MSG_DONTWAIT);
//             }

//             LOG_FILE(module, "Run handled for pf id: " + std::to_string(pf_id));
//             LOG_FILE(module, "Run handled isactive: " + std::to_string(s.is_active));
//             LOG_FILE(module, "Run handled isactive: " + std::to_string(portfolios[pf_id].is_active));

//             push_portfolio(portfolios[pf_id]); // pushing params to shm for db
//             push_params(s);                    // pushing params to shm for db
//             push_order_data(s);                // pushing order data to shm for db
//             break;
//         }

//         case FrontendMessageType::Edit:
//         {

//             LOG_FILE(module, "EDIT CAME FOR pf id:" + std::to_string(msg.portfolio_id));
//             auto &it = portfolios[msg.portfolio_id];

//             switch (it.kind)
//             {
//             case StrategyKind::CONREV_IOC:
//             {

//                 auto &conrev_params = it.params.conrev;
//                 conrev_params.max_lots = msg.edit.params.CONREV_IOC.max_lots;
//                 LOG_FILE(module, "Max lot for pf id :" + std::to_string(msg.portfolio_id) + " max lots:" + std::to_string(conrev_params.max_lots));
//                 conrev_params.sol = msg.edit.params.CONREV_IOC.sol;
//                 conrev_params.con_flag = msg.edit.params.CONREV_IOC.con_flag;
//                 LOG_FILE(module, "con flag: " + std::to_string(msg.edit.params.CONREV_IOC.con_flag));

//                 conrev_params.spread = msg.edit.params.CONREV_IOC.spread;

//                 LOG_FILE(module, "Edited Traded:" + std::to_string(it.order_data.conrev.traded_qty));
//                 LOG_FILE(module, "Edited Order:" + std::to_string(it.order_data.conrev.ordered_qty));
//                 break;
//             }
//             case StrategyKind::CONREV_BID:
//             {

//                 auto &bidding_params = it.params.three_leg_bidding;
//                 bidding_params.max_lots = msg.edit.params.CONREV_BID.max_lots;
//                 bidding_params.sol = msg.edit.params.CONREV_BID.sol;
//                 bidding_params.spread = msg.edit.params.CONREV_BID.spread;

//                 bidding_params.is_opportunity = msg.edit.params.CONREV_BID.opp_check;
//                 bidding_params.leg1_spread_threshold = msg.edit.params.CONREV_BID.diff;
//                 bidding_params.legs2_timeout_us = msg.edit.params.CONREV_BID.timer;
//                 bidding_params.legs3_timeout_us = msg.edit.params.CONREV_BID.timer;

//                 break;
//             }
//             case StrategyKind::BOX_1_1_1_1:
//             {
//                 auto &bidding_params = it.params.box_bidding;
//                 bidding_params.max_lots = msg.edit.params.BOX_1_1_1_1.maxLots;
//                 bidding_params.sol = msg.edit.params.BOX_1_1_1_1.sol;
//                 bidding_params.flip_box_enabled = msg.edit.params.BOX_1_1_1_1.flipBoxEnabled;
//                 bidding_params.price_difference = msg.edit.params.BOX_1_1_1_1.priceDifference;
//                 if (bidding_params.flip_box_enabled)
//                     bidding_params.flip_price_difference = msg.edit.params.BOX_1_1_1_1.priceDifference;

//                 bidding_params.is_opportunity = msg.edit.params.BOX_1_1_1_1.isOpportunity;
//                 bidding_params.leg1_spread_threshold = msg.edit.params.BOX_1_1_1_1.leg1SpreadThreshold;
//                 bidding_params.leg1_timeout_us = msg.edit.params.BOX_1_1_1_1.TimeoutUs;
//                 bidding_params.legs2_timeout_us = msg.edit.params.BOX_1_1_1_1.TimeoutUs;
//                 bidding_params.legs3_timeout_us = msg.edit.params.BOX_1_1_1_1.TimeoutUs;
//                 bidding_params.legs4_timeout_us = msg.edit.params.BOX_1_1_1_1.TimeoutUs;

//                 LOG_FILE(module, "leg1_timeout_us: " + std::to_string(bidding_params.leg1_timeout_us) + " " + std::to_string(bidding_params.leg1_timeout_us) + " " + std::to_string(bidding_params.leg1_timeout_us) + " " + std::to_string(bidding_params.leg1_timeout_us));

//                 break;
//             }
//             case StrategyKind::BOX_2_1_1:
//             {
//                 auto &box_params = it.params.box_ioc;
//                 auto &box_order_data = it.order_data.box_ioc;
//                 box_params.max_lots = msg.edit.params.BOX_2_1_1.max_lots;
//                 box_params.sol = msg.edit.params.BOX_2_1_1.sol;
//                 box_params.is_flip_box = msg.edit.params.BOX_2_1_1.flipBoxEnabled;
//                 box_order_data.is_flip_box = msg.edit.params.BOX_2_1_1.flipBoxEnabled;

//                 box_params.price_difference = msg.edit.params.BOX_2_1_1.priceDifference;
//                 box_params.timer_ms = msg.edit.params.BOX_2_1_1.coverLegsTimeoutUs;

//                 LOG_FILE(module, "BoxIocStrategyParams:");
//                 LOG_FILE(module, "  call_itm_token: " + std::to_string(box_params.call_itm_token));
//                 LOG_FILE(module, "  put_otm_token: " + std::to_string(box_params.put_otm_token));
//                 LOG_FILE(module, "  call_otm_token: " + std::to_string(box_params.call_otm_token));
//                 LOG_FILE(module, "  put_itm_token: " + std::to_string(box_params.put_itm_token));
//                 LOG_FILE(module, "  price_difference: " + std::to_string(box_params.price_difference));
//                 LOG_FILE(module, "  is_flip_box: " + std::string(box_params.is_flip_box ? "true" : "false"));
//                 LOG_FILE(module, "  max_lots: " + std::to_string(box_params.max_lots));
//                 LOG_FILE(module, "  sol: " + std::to_string(box_params.sol));
//                 LOG_FILE(module, "  timer_ms: " + std::to_string(box_params.timer_ms));
//                 LOG_FILE(module, "  strike diff: " + std::to_string(box_order_data.strike_difference));
//                 break;
//             }

//             default:
//                 LOG_COUT("Unknown strategy kind in Edit message");
//                 std::cerr << "Unknown strategy kind in Edit message\n";
//                 break;
//             }

//             LOG_COUT("Edited portfolio:" << msg.portfolio_id);
//             LOG_FILE(module, "Edited portfolio:" + std::to_string(msg.portfolio_id));
//             LOG_FILE(module, "Active:" + std::to_string(it.is_active));
//             LOG_FILE(module, "Terminate:" + std::to_string(it.terminate));

//             FrontendMessage ack_msg{};
//             ack_msg.msg_type = FrontendMessageType::EditAck;
//             ack_msg.portfolio_id = msg.portfolio_id;
//             LOG_FILE(module, "Sending to frontend16");
//             if (socketManager.getFrontendClientSocket() != -1)
//             {
//                 send(socketManager.getFrontendClientSocket(), &ack_msg, sizeof(ack_msg), MSG_DONTWAIT);
//             }
//             push_portfolio(it);
//             push_params(it);
//             push_order_data(it);
//             break;
//         }

//         case FrontendMessageType::Stop:
//         {
//             // we can not deactivate directly if its in running state than.
//             LOG_FILE(module, "Stop came for pf id: " + std::to_string(msg.portfolio_id));
//             LOG_LIVE(module, "Stop came for pf id: " + std::to_string(msg.portfolio_id));
//             auto &portfolio = portfolios[msg.portfolio_id];
//             portfolio.stop_requested = true; // Mark for stopping

//             FrontendMessage ack_msg{};
//             ack_msg.msg_type = FrontendMessageType::StopAck;
//             ack_msg.portfolio_id = msg.portfolio_id;
//             ack_msg.ack.req_status = RequestStatus::NotStopped;
//             ack_msg.ack.status_reason = StatusReason::IterationOn;
//             LOG_FILE(module, "iteration1:?" + std::to_string(portfolio.is_iter_over));

//             if (portfolio.is_iter_over)
//             {
//                 LOG_FILE(module, "iteration2:?" + std::to_string(portfolio.is_iter_over));
//                 portfolio.is_active = false;
//                 ack_msg.ack.req_status = RequestStatus::Stopped;
//             }
//             else
//             {
//                 portfolio.stop_reason = UpdateReason::DelayedStopped;
//             }
//             LOG_FILE(module, "Sending to frontend14");
//             if (socketManager.getFrontendClientSocket() != -1)
//             {
//                 send(socketManager.getFrontendClientSocket(), &ack_msg, sizeof(ack_msg), MSG_DONTWAIT);
//             }
//             push_portfolio(portfolios[msg.portfolio_id]);

//             break;
//         }

//         case FrontendMessageType::ForceStop:
//         {
//             // we can not deactivate directly if its in running state than.
//             LOG_FILE(module, "ForceStop came");
//             auto sids = msg.forcestop.sids;
//             auto pf_count = msg.forcestop.sid_count;
//             LOG_FILE(module, "ForceStop came with count : " + std::to_string(msg.forcestop.sid_count));

//             for (int i = 0; i < pf_count; i++)
//             {
//                 uint16_t portfolio_id = msg.forcestop.sids[i];
//                 LOG_FILE(module, "ForceStop came for pf id:" + std::to_string(portfolio_id));

//                 if (portfolio_id < MAX_PORTFOLIOS && portfolio_initialized[portfolio_id])
//                 {
//                     auto &portfolio = portfolios[portfolio_id];
//                     if (!portfolio.is_active)
//                     {
//                         LOG_FILE(module, "ForceStop came for pf id but its not active:" + std::to_string(portfolio_id));

//                         continue;
//                     }
//                     portfolio.is_active = false;
//                     portfolio.stop_requested = true;
//                     // portfolio.stop_reason = UpdateReason::
//                     if (!portfolio.is_iter_over)
//                     {
//                         portfolio.stale_status = StaleStatus::FORCE_STOP;
//                         FrontendMessage status_update{};
//                         status_update.msg_type = FrontendMessageType::StaleStatusUpdate; // FORCESTOPSTALE, RMSStale
//                         status_update.portfolio_id = portfolio_id;
//                         status_update.stale_status_update.status = StaleStatus::FORCE_STOP;
//                         if (socketManager.getFrontendClientSocket() != -1)
//                         {
//                             LOG_FILE(module, "Sending Force Stop stale status");
//                             send(socketManager.getFrontendClientSocket(), &status_update, sizeof(status_update), MSG_DONTWAIT);
//                         }
//                     }
//                     else
//                     {

//                         FrontendMessage ack_msg{};
//                         ack_msg.msg_type = FrontendMessageType::ForceStopAck;
//                         ack_msg.portfolio_id = portfolio_id;
//                         if (socketManager.getFrontendClientSocket() != -1)
//                         {
//                             LOG_FILE(module, "ForceStop Ack sending to frontend");

//                             send(socketManager.getFrontendClientSocket(), &ack_msg, sizeof(ack_msg), MSG_DONTWAIT);
//                         }
//                     }

//                      // Cancel all open orders for this portfolio
//                     auto it = open_orders.find(portfolio_id);
//                     if (it != open_orders.end())
//                     {

//                         for (uint32_t oms_order_id : it->second)
//                         {
//                             LOG_FILE(module, "ForceStop came for pf id :" + std::to_string(portfolio_id) + ", Active Orders are sending cancel for:" + std::to_string(oms_order_id));
//                             LOG_LIVE(module, "ForceStop came for pf id :" + std::to_string(portfolio_id) + ", Active Orders are sending cancel for:" + std::to_string(oms_order_id));
//                             bool success = order_manager->sendCancelPlacement(portfolio_id, oms_order_id);
//                             if (!success)
//                             {
//                                 LOG_FILE(module, "Failed to cancel order " + std::to_string(oms_order_id) +
//                                                      " for pf id: " + std::to_string(portfolio_id));
//                             }
//                         }

                       
//                     }

//                     push_portfolio(portfolio); // pushing portoflio to shm for db
//                 }
//             }

//             break;
//         }

//         case FrontendMessageType::Remove:
//         {

//             LOG_FILE(module, "Remove came with pf id:" + std::to_string(msg.portfolio_id));

//             auto &it = portfolios[msg.portfolio_id];
//             if (it.portfolio_id == -1)
//             {
//                 FrontendMessage ack_msg{};
//                 ack_msg.msg_type = FrontendMessageType::RemoveAck;
//                 ack_msg.portfolio_id = msg.portfolio_id;
//                 ack_msg.ack.req_status = RequestStatus::NotRemoved;
//                 LOG_FILE(module, "Sending to frontend11");
//                 if (socketManager.getFrontendClientSocket() != -1)
//                 {
//                     send(socketManager.getFrontendClientSocket(), &ack_msg, sizeof(ack_msg), MSG_DONTWAIT);
//                 }
//                 LOG_FILE(module, "not remove pf id not exist pf id is: " + std::to_string(msg.portfolio_id));

//                 break;
//             }
//             portfolio_initialized[msg.portfolio_id] = false;
//             it.is_active = 0;
//             it.terminate = 1;

//             FrontendMessage ack_msg{};
//             ack_msg.msg_type = FrontendMessageType::RemoveAck;
//             ack_msg.portfolio_id = msg.portfolio_id;
//             ack_msg.ack.req_status = RequestStatus::Removed;
//             LOG_FILE(module, "Sending to frontend12");
//             if (socketManager.getFrontendClientSocket() != -1)
//             {
//                 send(socketManager.getFrontendClientSocket(), &ack_msg, sizeof(ack_msg), MSG_DONTWAIT);
//             }

//             break;
//         }

//         case FrontendMessageType::RecoveryRequest:
//         {

//             std::map<uint16_t, PortfolioShm> portfolio_map;

//             for (int i = 0; i < MAX_PORTFOLIOS; ++i)
//             {
//                 if (portfolio_initialized[i] == false)
//                     continue;
//                 const Portfolio &src = portfolios[i];

//                 PortfolioShm dst;
//                 dst.portfolio_id = src.portfolio_id;
//                 dst.kind = src.kind;
//                 dst.leg_count = src.leg_count;
//                 dst.is_active = src.is_active;
//                 dst.terminate = src.terminate;
//                 dst.is_iter_over = src.is_iter_over;
//                 dst.stale_status = src.stale_status;
//                 dst.stop_requested = src.stop_requested;
//                 dst.traded_qty = src.traded_qty;
//                 dst.achieved_spread = src.achieved_spread;

//                 for (int j = 0; j < 4; ++j)
//                 {
//                     dst.legs[j] = src.legs[j];
//                 }

//                 dst.params.kind = src.kind;

//                 switch (src.kind)
//                 {
//                 case StrategyKind::CONREV_IOC:
//                 {
//                     dst.params.CONREV_IOC.con_flag = src.params.conrev.con_flag;
//                     dst.params.CONREV_IOC.max_lots = src.params.conrev.max_lots;
//                     dst.params.CONREV_IOC.sol = src.params.conrev.sol;
//                     dst.params.CONREV_IOC.spread = src.params.conrev.spread;

//                     break;
//                 }
//                 case StrategyKind::CONREV_BID:
//                 {
//                     dst.params.CONREV_BID.con_flag = src.params.three_leg_bidding.con_flag;
//                     dst.params.CONREV_BID.max_lots = src.params.three_leg_bidding.max_lots;
//                     dst.params.CONREV_BID.sol = src.params.three_leg_bidding.sol;
//                     dst.params.CONREV_BID.spread = src.params.three_leg_bidding.spread;

//                     dst.params.CONREV_BID.diff = src.params.three_leg_bidding.leg1_spread_threshold;
//                     dst.params.CONREV_BID.opp_check = src.params.three_leg_bidding.is_opportunity;
//                     dst.params.CONREV_BID.timer = src.params.three_leg_bidding.legs2_timeout_us;

//                     break;
//                 }
//                 case StrategyKind::BOX_1_1_1_1:
//                 {
//                     dst.params.BOX_1_1_1_1.maxLots = src.params.box_bidding.max_lots;
//                     dst.params.BOX_1_1_1_1.sol = src.params.box_bidding.sol;
//                     dst.params.BOX_1_1_1_1.flipBoxEnabled = src.params.box_bidding.flip_box_enabled;
//                     dst.params.BOX_1_1_1_1.priceDifference = src.params.box_bidding.price_difference;
//                     if (dst.params.BOX_1_1_1_1.flipBoxEnabled)
//                         dst.params.BOX_1_1_1_1.priceDifference = src.params.box_bidding.flip_price_difference;

//                     dst.params.BOX_1_1_1_1.isOpportunity = src.params.box_bidding.is_opportunity;
//                     dst.params.BOX_1_1_1_1.TimeoutUs = src.params.box_bidding.leg1_timeout_us;
//                     dst.params.BOX_1_1_1_1.leg1SpreadThreshold = src.params.box_bidding.leg1_spread_threshold;
//                     dst.params.BOX_1_1_1_1.entry_leg = src.params.box_bidding.entry_leg;

//                     std::cout << "max_lots: " << dst.params.BOX_1_1_1_1.maxLots << std::endl;
//                     std::cout << "sol: " << dst.params.BOX_1_1_1_1.sol << std::endl;
//                     std::cout << "flipBoxEnabled: " << dst.params.BOX_1_1_1_1.flipBoxEnabled << std::endl;
//                     std::cout << "priceDifference: " << dst.params.BOX_1_1_1_1.priceDifference << "src.priceDifference: " << src.params.box_bidding.price_difference << std::endl;
//                     std::cout << "isOpportunity: " << dst.params.BOX_1_1_1_1.isOpportunity << std::endl;
//                     std::cout << "TimeoutUs: " << dst.params.BOX_1_1_1_1.TimeoutUs << " src.TimeoutUs " << src.params.box_bidding.leg1_timeout_us << std::endl;
//                     std::cout << "leg1SpreadThreshold: " << dst.params.BOX_1_1_1_1.leg1SpreadThreshold << std::endl;
//                     std::cout << "entry_leg: " << dst.params.BOX_1_1_1_1.entry_leg << std::endl;

//                     break;
//                 }
//                 case StrategyKind::BOX_2_1_1:
//                 {

//                     const auto &b = src.params.box_ioc; // adjust to your actual source path

//                     dst.params.BOX_2_1_1.max_lots = b.max_lots;
//                     dst.params.BOX_2_1_1.sol = b.sol;
//                     dst.params.BOX_2_1_1.flipBoxEnabled = b.is_flip_box;       // true => reversion, false => conversion
//                     dst.params.BOX_2_1_1.priceDifference = b.price_difference; // paise (int64_t)

//                     dst.params.BOX_2_1_1.coverLegsTimeoutUs = (b.timer_ms);

//                     break;
//                 }

//                 default:
//                     LOG_COUT("Unknown strategy kind in Recovery Request message");
//                     break;
//                 }

//                 portfolio_map[dst.portfolio_id] = dst;
//             }

//             std::cout << "---- Portfolio Map ----\n";
//             for (const auto &[id, p] : portfolio_map)
//             {
//                 std::cout << "Portfolio ID: " << p.portfolio_id << "\n";
//                 std::cout << "  Kind: " << static_cast<int>(p.kind) << "\n";
//                 std::cout << "  Leg Count: " << static_cast<int>(p.leg_count) << "\n";
//                 std::cout << "  is_active: " << p.is_active << "\n";
//                 std::cout << "  terminate: " << p.terminate << "\n";
//                 std::cout << "  is_iter_over: " << p.is_iter_over << "\n";
//                 std::cout << "  stale_status: " << static_cast<int>(p.stale_status) << "\n";
//                 std::cout << "  stop_requested: " << p.stop_requested << "\n";
//                 std::cout << "  traded_qty: " << p.traded_qty << "\n";
//                 std::cout << "  achieved_spread: " << p.achieved_spread << "\n";

//                 for (int j = 0; j < 4; ++j)
//                 {
//                     const auto &leg = p.legs[j];
//                     std::cout << "  Leg[" << j << "]: token=" << leg.symbol_token
//                               << ", strike=" << leg.strike_price
//                               << ", side=" << static_cast<int>(leg.side)
//                               << ", lotsize=" << leg.lot_size
//                               << ", pro=" << leg.is_pro_account
//                               << ", type=" << static_cast<int>(leg.leg_type) << "\n";
//                 }
//                 std::cout << "------------------------\n";
//             }

//             std::cout << "---- OMS to Leg Map ----\n";
//             for (const auto &[oms_id, leg] : oms_to_leg)
//             {
//                 std::cout << "OMS ID: " << oms_id << "\n";
//                 std::cout << "  Token: " << leg.token << "\n";
//                 std::cout << "  Side: " << static_cast<int>(leg.side) << "\n";
//                 std::cout << "  Portfolio ID: " << leg.portfolio_id << "\n";
//                 std::cout << "  Fill Price Sum: " << leg.last_fill_price << "\n";
//                 std::cout << "  Fill Qty Sum: " << leg.fill_qty_sum << "\n";
//                 std::cout << "  Required Qty: " << leg.required_qty << "\n";
//                 std::cout << "  OMS Order ID: " << leg.oms_order_id << "\n";
//                 std::cout << "  Exchange Order ID: " << leg.exchange_order_id << "\n";
//                 std::cout << "  Exchange Modified Time: " << leg.exchange_modified_time << "\n";
//                 std::cout << "  Order State: " << static_cast<int>(leg.order_state) << "\n";
//                 std::cout << "------------------------\n";
//             }

//             std::vector<Trade> trades;

//             recover_trades(config.redis_host, config.redis_port, trades, config.redis_db_index);

//             std::cout << "---- Recovered Trades Hello ----\n";
//             for (const auto &t : trades)
//             {
//                 std::cout << "Trade: oms_order_id=" << t.oms_order_id
//                           << ", fill_qty=" << t.fill_qty
//                           << ", fill_price=" << t.fill_price
//                           << ", exchange_order_id=" << t.exchange_order_id
//                           << ", timestamp=" << t.timestamp
//                           << ", partial_fill=" << (t.partial_fill ? "true" : "false") << "\n";
//             }
//             std::cout << "------------------------\n";

//             std::ostringstream oss;

//             // Serialize portfolio_map
//             uint32_t portfolio_count = portfolio_map.size();
//             oss.write(reinterpret_cast<const char *>(&portfolio_count), sizeof(portfolio_count));
//             for (const auto &[id, p] : portfolio_map)
//             {
//                 oss.write(reinterpret_cast<const char *>(&p), sizeof(PortfolioShm));
//             }

//             // Serialize oms_to_leg
//             uint32_t oms_count = oms_to_leg.size();
//             oss.write(reinterpret_cast<const char *>(&oms_count), sizeof(oms_count));
//             for (const auto &[oms_id, leg] : oms_to_leg)
//             {
//                 oss.write(reinterpret_cast<const char *>(&oms_id), sizeof(oms_id));
//                 oss.write(reinterpret_cast<const char *>(&leg), sizeof(StrategyLegData));
//             }

//             // Serialize trades
//             uint32_t trade_count = trades.size();
//             oss.write(reinterpret_cast<const char *>(&trade_count), sizeof(trade_count));
//             for (const auto &t : trades)
//             {
//                 oss.write(reinterpret_cast<const char *>(&t), sizeof(Trade));
//             }

//             std::string payload = oss.str();

//             LOG_FILE(module, "Sending to frontend recovery with bytes:" + std::to_string(payload.size()) +
//                                  " (Portfolios:" + std::to_string(portfolio_count) +
//                                  ", OMS:" + std::to_string(oms_count) +
//                                  ", Trades:" + std::to_string(trade_count) + ")");

//             FrontendMessage ack_msg{};
//             ack_msg.msg_type = FrontendMessageType::RecoveryRequestAck;
//             ack_msg.recovery_ack.recovery_bytes = payload.size();
//             LOG_FILE(module, "Sending to frontend RecoveryRequestAck with bytes:" + std::to_string(payload.size()));
//             // copy the userId from recovery_req into recovery_ack
//             std::memcpy(ack_msg.recovery_ack.user_id,
//                         msg.recovery_req.user_id,
//                         sizeof(ack_msg.recovery_ack.user_id));

//             LOG_FILE(module, "Sending to frontend RecoveryRequestAck with bytes:" 
//                             + std::to_string(payload.size())
//                             + " for user_id:" + std::string(msg.recovery_req.user_id));
//             if (socketManager.getFrontendClientSocket() != -1)
//             {
//                 send(socketManager.getFrontendClientSocket(), &ack_msg, sizeof(ack_msg), MSG_DONTWAIT);
//             }

//             if (socketManager.getFrontendClientSocket() != -1)
//             {
//                 send(socketManager.getFrontendClientSocket(), payload.data(), payload.size(), MSG_DONTWAIT);
//             }

//             break;
//         }
//         }
//     }

//     // Log buffer utilization if it's getting high
//     if (frontend_rx_buffer.utilization() > 80.0f) [[unlikely]]
//     {
//         LOG_FILE(module, "WARNING: Frontend buffer utilization at " +
//                              std::to_string(frontend_rx_buffer.utilization()) + "%");
//     }
// }
