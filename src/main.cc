// main.cc — entry point.
#include <cstdio>
#include <exception>

#include "game.h"

int main(int argc, char **argv)
{
  tile::Game game;
  try
  {
    return game.run(argc, argv);
  }
  catch (const std::exception &e)
  {
    // SDL may not be initialized yet at this point; stdio is always safe.
    std::fprintf(stderr, "fatal: %s\n", e.what());
    return 1;
  }
}
