#include "EngineStates.h"
#include <Arduino.h>
#include <algorithm>
#include <vector>

#include <cstdlib>
#include <ctime>
using namespace std;

#include <Chess/Engine.h>
#include <Chess/Parse.h>
#include <Chess/Print.h>

#include "../ChessActivity.h"
#include "../ChessState.h"
#include "MoveStates.h"

///////////////////// EngineState ////////////////////

static unsigned long searchDeadline = 0;
static bool searchTimedOut = false;

static int evalPos(const Chess::Board& b, Chess::Color me) {
  static const int vals[] = {0, 0, 900, 330, 320, 500, 100};
  int score = 0;
  for (int i = 0; i < 64; i++) {
    Chess::Piece p = b.pieces[i];
    if (p == Chess::Empty) continue;
    int t = Chess::type(p), v = vals[t], r = i / 8, c = i % 8;
    if (r >= 2 && r <= 5 && c >= 2 && c <= 5) v += 12;
    if (t == Chess::Pawn) v += (Chess::color(p) == Chess::White ? (6 - r) : (r - 1)) * 6;
    score += (Chess::color(p) == me) ? v : -v;
  }
  return score;
}

static int abSearch(ChessActivity* act, int d, int a, int b, bool maxP, Chess::Color me, int& nodes) {
  if ((++nodes & 63) == 0 && searchDeadline > 0 && millis() >= searchDeadline) { searchTimedOut = true; return 0; }
  auto res = act->game.result();
  if (res == Chess::Game::Checkmate) return maxP ? (-10000 - d) : (10000 + d);
  if (res == Chess::Game::Stalemate || d == 0) return res == Chess::Game::Stalemate ? 0 : evalPos(act->board, me);
  auto moves = act->game.moves();
  int best = maxP ? -99999 : 99999;
  for (const auto& m : moves) {
    act->board.make(m);
    int val = abSearch(act, d - 1, a, b, !maxP, me, nodes);
    act->board.undo();
    if (searchTimedOut) return 0;
    if (maxP) { if (val > best) best = val; if (best > a) a = best; }
    else { if (val < best) best = val; if (best < b) b = best; }
    if (b <= a) break;
  }
  return best;
}

static void playAiMove(ChessActivity* act) {
  if (act->level == "Random") { act->engine->respond(); return; }
  auto moves = act->game.moves();
  if (moves.empty()) return;
  if (act->level == "Easy" && (rand() % 100) < 40) { act->board.make(moves[rand() % moves.size()]); return; }
  std::sort(moves.begin(), moves.end(), [&](const Chess::Move& x, const Chess::Move& y) {
    return (act->board.pieces[x.to] != Chess::Empty) > (act->board.pieces[y.to] != Chess::Empty);
  });
  int maxD = (act->level == "Easy") ? 0 : (act->level == "Medium") ? 1 : (act->level == "Hard") ? 2 : 4;
  searchDeadline = (act->level == "Impossible") ? (millis() + 30000UL) : 0;
  searchTimedOut = false;
  Chess::Color me = act->board.turn;
  Chess::Move chosen = moves[0];
  int nodes = 0;
  for (int d = (act->level == "Impossible" ? 1 : maxD); d <= maxD; d++) {
    int bestScore = -99999;
    std::vector<Chess::Move> bestMoves;
    for (const auto& m : moves) {
      act->board.make(m);
      int sc = abSearch(act, d, -99999, 99999, false, me, nodes);
      act->board.undo();
      if (searchTimedOut) break;
      if (sc > bestScore) { bestScore = sc; bestMoves = {m}; }
      else if (sc == bestScore) bestMoves.push_back(m);
    }
    if (searchTimedOut) break;
    if (!bestMoves.empty()) chosen = bestMoves[rand() % bestMoves.size()];
  }
  act->board.make(chosen);
}

EngineState::EngineState(ChessActivity* activity) : ChessState(activity) { activity->btnRight = "New"; }

ChessState* EngineState::right() {
  delete this;
  return new MoveStartState(activity, new EngineRunningState(activity, true));
}

///////////////////// EngineRunningState ////////////////////

EngineRunningState::EngineRunningState(ChessActivity* activity, bool reset) : EngineState(activity) {
  activity->btnLeft = "";

  activity->move = Chess::Move{};
  activity->moves.clear();

  if (reset) {
    activity->infoText = "Good luck";
    Chess::Parse::fen(Chess::StartingPosition, activity->board);    activity->storage.appendGameLog("\n=== New Game vs " + activity->level + " ===\n");

    srand(time(0));
    activity->pov = (rand() % 2) ? Chess::White : Chess::Black;

    if (activity->pov == Chess::Black) {
      playAiMove(activity);
      activity->storage.appendGameLog("Bot: " + Chess::Print::move(activity->board.last) + "\n");
    }

  } else {
    activity->infoText = "Your turn";
    Chess::Parse::fen(activity->storage.loadPosition(), activity->board);
    activity->pov = activity->board.turn;
  }
}

ChessState* EngineRunningState::move(Chess::Move move) {
  activity->board.make(move);
  activity->storage.appendGameLog("You: " + Chess::Print::move(move) + "  ");

  if (activity->game.result() != Chess::Game::Ongoing) {
    delete this;
    return new EngineOverState(activity, "You");
  }

  activity->infoText = "Thinking...";
  activity->requestUpdateAndWait();

  playAiMove(activity);
  activity->storage.appendGameLog("Bot: " + Chess::Print::move(activity->board.last) + "\n");
  activity->infoText = "Your turn";

  if (activity->game.result() != Chess::Game::Ongoing) {
    delete this;
    return new EngineOverState(activity, "I");
  }

  activity->storage.savePosition(Chess::Print::fen(activity->board));
  activity->movesSinceRefresh += 2;

  return new MoveStartState(activity, this);
}

///////////////// EngineOverState ////////////

EngineOverState::EngineOverState(ChessActivity* activity, string winner) : EngineState(activity) {
  activity->btnUp = "";
  activity->btnDown = "";
  activity->btnLeft = "";

  if (activity->game.result() == Chess::Game::Checkmate) {
    activity->statusText = "CHECKMATE!";
    activity->infoText = "Game over. " + winner + " won.";
  } else {
    activity->statusText = "Stalemate =|";
    activity->infoText = "Game over. It's a draw.";
  }
}
