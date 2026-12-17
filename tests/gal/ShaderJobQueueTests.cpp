// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// scfa/gal/effects/ShaderJobQueue.h: the shader workers read the cached shaders of every effect first, then compile
// what the listed pipelines wait for, then the rest, each in the order it came.

#include <gtest/gtest.h>

#include <string>

#include "scfa/gal/effects/ShaderJobQueue.h"

using scfa::gal::effects::ShaderJobQueue;
using scfa::gal::effects::ShaderTurn;

TEST(
  GalShaderJobQueue,
  WhatAPipelineWaitsForGoesBeforeTheRestAndAfterTheCache
)
{
  std::string done;
  const auto writes = [&done](const char letter) {
    return [&done, letter] {
      done += letter;
    };
  };
  ShaderJobQueue jobs;
  EXPECT_TRUE(jobs.Empty());
  jobs.Push(ShaderTurn::Rest, writes('r'));
  jobs.Push(ShaderTurn::Rest, writes('s'));
  jobs.Push(ShaderTurn::Awaited, writes('a'));
  jobs.Push(ShaderTurn::CacheRead, writes('c'));
  jobs.Push(ShaderTurn::Awaited, writes('b'));
  jobs.Push(ShaderTurn::CacheRead, writes('d'));
  jobs.Pop()();
  jobs.Pop()();
  jobs.Pop()();
  jobs.Push(ShaderTurn::CacheRead, writes('e')); // an effect made meanwhile
  while (!jobs.Empty()) {
    jobs.Pop()();
  }
  EXPECT_EQ(done, "cdaebrs");
}
