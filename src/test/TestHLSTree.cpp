/*
 *  Copyright (C) 2021 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "TestHelper.h"
#include "../CompKodiProps.h"
#include "../SrvBroker.h"

#include <gtest/gtest.h>

#include <utility>

// Period duration as updated by the HLS parser on live manifest updates
#define PERIOD_DURATION(period) ((period)->GetDuration())


class HLSTreeTest : public ::testing::Test
{
protected:
  void SetUp() override
  {
    m_reprChooser = new CTestRepresentationChooserDefault();
    tree = new HLSTestTree();
  }

  void TearDown() override
  {
    tree->Uninitialize();
    testHelper::effectiveUrl.clear();
    delete tree;
    tree = nullptr;
    delete m_reprChooser;
    m_reprChooser = nullptr;
  }

  void OpenTestFileMaster(std::string filePath)
  {
    OpenTestFileMaster(filePath, "http://foo.bar/" + filePath);
  }

  bool OpenTestFileMaster(std::string filePath, std::string url)
  {
    return OpenTestFileMaster(filePath, url, {}, std::vector<std::string_view>{});
  }

  bool OpenTestFileMaster(std::string filePath,
                          std::string url,
                          std::map<std::string, std::string> manifestHeaders,
                          std::vector<std::string_view> supportedKeySystems)
  {
    testHelper::testFile = filePath;

    CSrvBroker::GetInstance()->Init({});

    // Download the manifest
    UTILS::CURL::HTTPResponse resp;
    if (!testHelper::DownloadFile(url, {}, {}, resp))
    {
      LOG::Log(LOGERROR, "Cannot download \"%s\" DASH manifest file.", url.c_str());
      return false;
    }

    ADP::KODI_PROPS::ChooserProps chooserProps;
    m_reprChooser->Initialize(chooserProps);
    // We set the download speed to calculate the initial network bandwidth
    m_reprChooser->SetDownloadSpeed(500000);

    tree->Configure(m_reprChooser, supportedKeySystems, "");

    // Parse the manifest
    if (!tree->Open(resp.effectiveUrl, resp.headers, resp.data))
    {
      LOG::Log(LOGERROR, "Cannot open \"%s\" HLS manifest.", url.c_str());
      return false;
    }

    tree->PostOpen();
    tree->m_currentAdpSet = tree->m_periods[0]->GetAdaptationSets()[0].get();
    tree->m_currentRepr = tree->m_currentAdpSet->GetRepresentations()[0].get();
    return true;
  }

  bool OpenTestFileVariant(std::string filePath,
                           std::string url,
                           PLAYLIST::CPeriod* per,
                           PLAYLIST::CAdaptationSet* adp,
                           PLAYLIST::CRepresentation* rep)
  {
    if (!url.empty())
      rep->SetSourceUrl(url);

    testHelper::testFile = filePath;
    return tree->PrepareRepresentation(per, adp, rep);
  }

  void RunManifestUpdate(std::string filePath)
  {
    static_cast<HLSTestTree*>(tree)->RunManifestUpdate(filePath);
  }

  // Open hls/live_ads/master.m3u8 (video and audio), enable the representations
  // of the given adaptation sets (as the streams do when playback starts), then
  // load the first variant for each of them
  bool OpenLiveAdsVariant(std::string filePath, size_t adpSetCount)
  {
    if (!OpenTestFileMaster("hls/live_ads/master.m3u8", "https://foo.bar/master.m3u8"))
      return false;
    PLAYLIST::CPeriod* period = tree->m_periods[0].get();
    if (period->GetAdaptationSets().size() < adpSetCount)
      return false;
    for (size_t i = 0; i < adpSetCount; ++i)
      period->GetAdaptationSets()[i]->GetRepresentations()[0]->SetIsEnabled(true);
    for (size_t i = 0; i < adpSetCount; ++i)
    {
      PLAYLIST::CAdaptationSet* adp = period->GetAdaptationSets()[i].get();
      PLAYLIST::CRepresentation* rep = adp->GetRepresentations()[0].get();
      if (!OpenTestFileVariant(filePath, rep->GetSourceUrl(), period, adp, rep))
        return false;
    }
    return true;
  }

  adaptive::CHLSTree* tree;
  CHOOSER::IRepresentationChooser* m_reprChooser{nullptr};
};


TEST_F(HLSTreeTest, CalculateSourceUrl)
{
  OpenTestFileMaster("hls/1a2v_master.m3u8", "https://foo.bar/master.m3u8?param=foo");

  bool ret = OpenTestFileVariant("hls/fmp4_noenc_v_stream_2.m3u8", "https://foo.bar/stream_2/out.m3u8",
                                 tree->m_currentPeriod, tree->m_currentAdpSet, tree->m_currentRepr);
  EXPECT_EQ(ret, true);

  std::string rep_url = tree->m_currentPeriod->GetAdaptationSets()[0]->GetRepresentations()[0]->GetSourceUrl();
  EXPECT_EQ(rep_url, "https://foo.bar/stream_2/out.m3u8");
}

TEST_F(HLSTreeTest, CalculateSourceUrlFromRedirectedMasterRelativeUri)
{
  testHelper::effectiveUrl = "https://foo.bar/master.m3u8";

  OpenTestFileMaster("hls/1a2v_master.m3u8", "https://baz.qux/master.m3u8");

  std::string rep_url = tree->m_currentPeriod->GetAdaptationSets()[0]->GetRepresentations()[0]->GetSourceUrl();

  EXPECT_EQ(rep_url, "https://foo.bar/stream_2/out.m3u8");

  bool ret = OpenTestFileVariant("hls/fmp4_noenc_v_stream_2.m3u8", "https://foo.bar/stream_2/out.m3u8", tree->m_currentPeriod,
                                 tree->m_currentAdpSet, tree->m_currentRepr);

  EXPECT_EQ(ret, true);

  rep_url = tree->m_currentPeriod->GetAdaptationSets()[0]->GetRepresentations()[0]->GetSourceUrl();
  EXPECT_EQ(rep_url, "https://foo.bar/stream_2/out.m3u8");
}

TEST_F(HLSTreeTest, CalculateSourceUrlFromRedirectedVariantAbsoluteUri)
{
  OpenTestFileMaster("hls/redirect_absolute_1v_master.m3u8", "https://baz.qux/master.m3u8");

  std::string rep_url = tree->m_currentPeriod->GetAdaptationSets()[0]->GetRepresentations()[0]->GetSourceUrl();

  EXPECT_EQ(rep_url, "https://bit.ly/abcd");

  testHelper::effectiveUrl = "https://foo.bar/stream_2/out.m3u8";

  bool ret = OpenTestFileVariant(
      "hls/fmp4_noenc_v_stream_2.m3u8", "https://bit.ly/abcd",
      tree->m_currentPeriod, tree->m_currentAdpSet, tree->m_currentRepr);

  EXPECT_EQ(ret, true);

  rep_url = tree->m_currentPeriod->GetAdaptationSets()[0]->GetRepresentations()[0]->GetSourceUrl();
  EXPECT_EQ(rep_url, "https://bit.ly/abcd");
}

TEST_F(HLSTreeTest, CalculateSourceUrlFromRedirectedMasterAndRedirectedVariantAbsoluteUri)
{
  testHelper::effectiveUrl = "https://baz.qux/master.m3u8";

  OpenTestFileMaster("hls/redirect_absolute_1v_master.m3u8", "https://link.to/1234");

  std::string rep_url = tree->m_currentPeriod->GetAdaptationSets()[0]->GetRepresentations()[0]->GetSourceUrl();

  EXPECT_EQ(rep_url, "https://bit.ly/abcd");

  testHelper::effectiveUrl = "https://foo.bar/stream_2/out.m3u8";

  bool ret = OpenTestFileVariant(
      "hls/fmp4_noenc_v_stream_2.m3u8", "https://bit.ly/abcd", tree->m_currentPeriod,
      tree->m_currentAdpSet, tree->m_currentRepr);

  EXPECT_EQ(ret, true);

  rep_url = tree->m_currentPeriod->GetAdaptationSets()[0]->GetRepresentations()[0]->GetSourceUrl();
  EXPECT_EQ(rep_url, "https://bit.ly/abcd");
}

TEST_F(HLSTreeTest,
       CalculateSourceUrlFromRedirectedMasterAndRedirectedVariantAbsoluteUriSameDomains)
{
  testHelper::effectiveUrl = "https://baz.qux/master.m3u8";

  OpenTestFileMaster("hls/redirect_absolute_1v_master.m3u8", "https://bit.ly/1234");

  std::string rep_url = tree->m_currentPeriod->GetAdaptationSets()[0]->GetRepresentations()[0]->GetSourceUrl();

  EXPECT_EQ(rep_url, "https://bit.ly/abcd");

  testHelper::effectiveUrl = "https://foo.bar/stream_2/out.m3u8";

  bool ret = OpenTestFileVariant(
      "hls/fmp4_noenc_v_stream_2.m3u8", "https://bit.ly/abcd", tree->m_currentPeriod, tree->m_currentAdpSet, tree->m_currentRepr);

  EXPECT_EQ(ret, true);

  rep_url = tree->m_currentPeriod->GetAdaptationSets()[0]->GetRepresentations()[0]->GetSourceUrl();
  EXPECT_EQ(rep_url, "https://bit.ly/abcd");
}

TEST_F(HLSTreeTest, OpenVariant)
{
  OpenTestFileMaster("hls/1a2v_master.m3u8", "https://foo.bar/master.m3u8");

  bool ret = OpenTestFileVariant(
      "hls/fmp4_noenc_v_stream_2.m3u8", "https://foo.bar/stream_2.m3u8", tree->m_currentPeriod, tree->m_currentAdpSet, tree->m_currentRepr);

  EXPECT_EQ(ret, true);
  EXPECT_EQ(tree->base_url_, "https://foo.bar/");
}

TEST_F(HLSTreeTest, ParseKeyUriStartingWithSlash)
{
  OpenTestFileMaster("hls/1v_master.m3u8", "https://foo.bar/hls/video/stream_name/master.m3u8");

  bool ret = OpenTestFileVariant(
      "hls/ts_aes_keyuriwithslash_stream_0.m3u8",
      "https://foo.bar/hls/video/stream_name/chunklist.m3u8", tree->m_currentPeriod, tree->m_currentAdpSet, tree->m_currentRepr);

  EXPECT_EQ(ret, true);
  std::string licUrl = tree->m_currentPeriod->GetPSSHSets()[1].m_licenseUrl;
  EXPECT_EQ(licUrl, "https://foo.bar/hls/key/key.php?stream=stream_name");
}

TEST_F(HLSTreeTest, ParseKeyUriStartingWithSlashFromRedirect)
{
  testHelper::effectiveUrl = "https://foo.bar/hls/video/stream_name/master.m3u8";

  OpenTestFileMaster("hls/1v_master.m3u8", "https://baz.qux/hls/video/stream_name/master.m3u8");

  bool ret = OpenTestFileVariant(
      "hls/ts_aes_keyuriwithslash_stream_0.m3u8",
      "https://foo.bar/hls/video/stream_name/chunklist.m3u8", tree->m_currentPeriod,
      tree->m_currentAdpSet, tree->m_currentRepr);

  EXPECT_EQ(ret, true);
  std::string licUrl = tree->m_currentPeriod->GetPSSHSets()[1].m_licenseUrl;
  EXPECT_EQ(licUrl, "https://foo.bar/hls/key/key.php?stream=stream_name");
}

TEST_F(HLSTreeTest, ParseKeyUriAbsolute)
{
  OpenTestFileMaster("hls/1v_master.m3u8", "https://foo.bar/hls/video/stream_name/master.m3u8");

  bool ret = OpenTestFileVariant(
      "hls/ts_aes_keyuriabsolute_stream_0.m3u8",
      "https://foo.bar/hls/video/stream_name/chunklist.m3u8", tree->m_currentPeriod, tree->m_currentAdpSet, tree->m_currentRepr);

  EXPECT_EQ(ret, true);
  EXPECT_EQ(tree->m_currentPeriod->GetPSSHSets()[1].m_licenseUrl,
            "https://foo.bar/hls/key/key.php?stream=stream_name");
}

TEST_F(HLSTreeTest, ParseKeyUriRelative)
{
  OpenTestFileMaster("hls/1v_master.m3u8", "https://foo.bar/hls/video/stream_name/master.m3u8");

  bool ret = OpenTestFileVariant(
      "hls/ts_aes_keyurirelative_stream_0.m3u8",
      "https://foo.bar/hls/video/stream_name/chunklist.m3u8", tree->m_currentPeriod, tree->m_currentAdpSet, tree->m_currentRepr);

  EXPECT_EQ(ret, true);
  std::string licUrl = tree->m_currentPeriod->GetPSSHSets()[1].m_licenseUrl;
  EXPECT_EQ(licUrl, "https://foo.bar/hls/key/key.php?stream=stream_name");
}

TEST_F(HLSTreeTest, ParseKeyUriRelativeFromRedirect)
{
  testHelper::effectiveUrl = "https://foo.bar/hls/video/stream_name/master.m3u8";

  OpenTestFileMaster("hls/1v_master.m3u8", "https://baz.qux/hls/video/stream_name/master.m3u8");
  std::string var_download_url = tree->m_currentPeriod->GetAdaptationSets()[0]->GetRepresentations()[0]->GetSourceUrl(); // https://baz.qux/hls/video/stream_name/ts_aes_uriwithslash_chunklist.m3u8

  bool ret = OpenTestFileVariant(
      "hls/ts_aes_keyurirelative_stream_0.m3u8",
      var_download_url,
      tree->m_currentPeriod,
      tree->m_currentAdpSet, tree->m_currentRepr);

  EXPECT_EQ(ret, true);
  std::string licUrl = tree->m_currentPeriod->GetPSSHSets()[1].m_licenseUrl;
  EXPECT_EQ(licUrl, "https://foo.bar/hls/key/key.php?stream=stream_name");
}

TEST_F(HLSTreeTest, PtsSetInMultiPeriod)
{
  OpenTestFileMaster("hls/1a2v_master.m3u8", "https://foo.bar/master.m3u8");
  std::string var_download_url = tree->m_currentPeriod->GetAdaptationSets()[0]->GetRepresentations()[0]->GetSourceUrl();

  {
    auto& periodFirst = tree->m_periods[0];

    bool ret =
        OpenTestFileVariant("hls/disco_fmp4_noenc_v_stream_1.m3u8", var_download_url,
                            periodFirst.get(), periodFirst->GetAdaptationSets()[0].get(),
                            periodFirst->GetAdaptationSets()[0]->GetRepresentations()[0].get());

    EXPECT_EQ(ret, true);

    auto& periodSecond = tree->m_periods[1];
    auto& adp0rep1 = periodSecond->GetAdaptationSets()[0]->GetRepresentations()[0];
    auto adp0rep1seg1 = adp0rep1->Timeline().GetFront();
    EXPECT_EQ(adp0rep1seg1->startPTS_, 0);
  }
  {
    auto& periodFirst = tree->m_periods[0];
    var_download_url =
        tree->m_currentPeriod->GetAdaptationSets()[1]->GetRepresentations()[0]->GetSourceUrl();
    bool ret =
        OpenTestFileVariant("hls/disco_fmp4_noenc_a_stream_0.m3u8", var_download_url,
                              periodFirst.get(), periodFirst->GetAdaptationSets()[1].get(),
                              periodFirst->GetAdaptationSets()[1]->GetRepresentations()[0].get());

    EXPECT_EQ(ret, true);

    auto& periodSecond = tree->m_periods[1];
    auto& adp1rep0 = periodSecond->GetAdaptationSets()[1]->GetRepresentations()[0];
    auto adp1rep0seg1 = adp1rep0->Timeline().GetFront();
    EXPECT_EQ(adp1rep0seg1->startPTS_, 0);
  }
}

TEST_F(HLSTreeTest, MultipleEncryptionSequence)
{
  testHelper::effectiveUrl = "https://foo.bar/hls/video/stream_name/master.m3u8";

  OpenTestFileMaster("hls/encrypt_master.m3u8", "https://baz.qux/hls/video/stream_name/master.m3u8");
  std::string var_download_url =
      tree->m_currentPeriod->GetAdaptationSets()[0]->GetRepresentations()[0]->GetSourceUrl();

  bool ret = OpenTestFileVariant("hls/encrypt_seq_stream.m3u8", var_download_url,
                                 tree->m_currentPeriod, tree->m_currentAdpSet, tree->m_currentRepr);

  EXPECT_EQ(ret, true);
  auto& periods = tree->m_periods;
  EXPECT_EQ(periods.size(), 3);

  // Check if each period has the period encryption state
  EXPECT_EQ(periods[0]->GetEncryptionState(), PLAYLIST::EncryptionState::UNENCRYPTED);
  EXPECT_EQ(periods[1]->GetEncryptionState(), PLAYLIST::EncryptionState::ENCRYPTED_CK);
  EXPECT_EQ(periods[2]->GetEncryptionState(), PLAYLIST::EncryptionState::UNENCRYPTED);
}

TEST_F(HLSTreeTest, MultipleEncryptionSequenceDrmNoKSMaster)
{
  // Open the master manifest without any supported key system
  // OpenTestFileMaster must return false to prevent ISA to process child manifests
  // since master manifest contains EXT-X-SESSION-KEY used to check supported ks's
  testHelper::effectiveUrl = "https://foo.bar/hls/video/stream_name/master.m3u8";

  bool ret = OpenTestFileMaster("hls/encrypt_master_drm.m3u8",
                                "https://baz.qux/hls/video/stream_name/master.m3u8", {}, std::vector<std::string_view>{});
  EXPECT_EQ(ret, false);
}

TEST_F(HLSTreeTest, MultipleEncryptionSequenceDrmNoKS)
{
  // Open the master manifest without any supported key system
  // OpenTestFileMaster must return true and process child manifests
  // since master manifest DO NOT contains EXT-X-SESSION-KEY
  testHelper::effectiveUrl = "https://foo.bar/hls/video/stream_name/master.m3u8";

  bool ret = OpenTestFileMaster("hls/encrypt_master.m3u8",
                                "https://baz.qux/hls/video/stream_name/master.m3u8", {}, std::vector<std::string_view>{});

  EXPECT_EQ(ret, true);

  std::string var_download_url =
      tree->m_currentPeriod->GetAdaptationSets()[0]->GetRepresentations()[0]->GetSourceUrl();

  ret = OpenTestFileVariant("hls/encrypt_seq_stream_drm.m3u8", var_download_url,
                            tree->m_currentPeriod, tree->m_currentAdpSet, tree->m_currentRepr);

  EXPECT_EQ(ret, true);
  auto& periods = tree->m_periods;
  EXPECT_EQ(periods.size(), 2);

  // Check if each period has the period encryption state
  EXPECT_EQ(periods[0]->GetEncryptionState(), PLAYLIST::EncryptionState::NOT_SUPPORTED);
  EXPECT_EQ(periods[1]->GetEncryptionState(), PLAYLIST::EncryptionState::NOT_SUPPORTED);
}

TEST_F(HLSTreeTest, MultipleEncryptionSequenceDrm)
{
  // Open the master manifest with the supported Widevine key system
  // OpenTestFileMaster must return true and process child manifests
  testHelper::effectiveUrl = "https://foo.bar/hls/video/stream_name/master.m3u8";

  bool ret = OpenTestFileMaster("hls/encrypt_master_drm.m3u8",
    "https://baz.qux/hls/video/stream_name/master.m3u8", {}, std::vector<std::string_view>{URN_WIDEVINE});

  EXPECT_EQ(ret, true);

  std::string var_download_url =
      tree->m_currentPeriod->GetAdaptationSets()[0]->GetRepresentations()[0]->GetSourceUrl();

  ret = OpenTestFileVariant("hls/encrypt_seq_stream_drm.m3u8", var_download_url,
                            tree->m_currentPeriod, tree->m_currentAdpSet, tree->m_currentRepr);

  EXPECT_EQ(ret, true);
  auto& periods = tree->m_periods;
  EXPECT_EQ(periods.size(), 2);

  // Check if each period has the period encryption state
  EXPECT_EQ(periods[0]->GetEncryptionState(), PLAYLIST::EncryptionState::ENCRYPTED_DRM);
  EXPECT_EQ(periods[1]->GetEncryptionState(), PLAYLIST::EncryptionState::ENCRYPTED_DRM);
}

namespace
{
size_t PeriodIndex(adaptive::CHLSTree* tree, const PLAYLIST::CPeriod* period)
{
  for (size_t i = 0; i < tree->m_periods.size(); ++i)
  {
    if (tree->m_periods[i].get() == period)
      return i;
  }
  return std::string::npos;
}

PLAYLIST::CRepresentation* Repr(PLAYLIST::CPeriod* period, size_t adpSet = 0)
{
  return period->GetAdaptationSets()[adpSet]->GetRepresentations()[0].get();
}

std::string FirstSegUrl(PLAYLIST::CPeriod* period, size_t adpSet = 0)
{
  const PLAYLIST::CSegment* seg = std::as_const(*Repr(period, adpSet)).Timeline().GetFront();
  return seg ? seg->url : "";
}

// Same choice as CSession::SeekChapter(GetChapter() + 1) at the end of a period
PLAYLIST::CPeriod* SwitchToNextPeriod(adaptive::CHLSTree* tree)
{
  const size_t next = PeriodIndex(tree, tree->m_currentPeriod) + 1;
  if (next >= tree->m_periods.size())
    return nullptr;
  tree->m_currentPeriod = tree->m_periods[next].get();
  return tree->m_currentPeriod;
}

// Periods are ordered by sequence number, and the periods after the current one
// (the ones the player switches to) have segments in all given adaptation sets
void CheckPeriods(adaptive::CHLSTree* tree, size_t adpSetCount, const std::string& label)
{
  SCOPED_TRACE(label);
  const size_t current = PeriodIndex(tree, tree->m_currentPeriod);
  ASSERT_NE(current, std::string::npos);
  for (size_t i = 1; i < tree->m_periods.size(); ++i)
  {
    EXPECT_LT(tree->m_periods[i - 1]->GetSequence(), tree->m_periods[i]->GetSequence());
  }
  for (size_t i = current + 1; i < tree->m_periods.size(); ++i)
  {
    for (size_t adp = 0; adp < adpSetCount; ++adp)
      EXPECT_FALSE(Repr(tree->m_periods[i].get(), adp)->Timeline().IsEmpty());
  }
}
} // namespace

// With EXT-X-DISCONTINUITY-SEQUENCE, the outdated period in use is cleared, not deleted:
// then the position of the last parsed period in m_periods is not the number of
// discontinuities in the update
TEST_F(HLSTreeTest, LiveDurationOfLastPeriodWithOutdatedPeriodInUse)
{
  ASSERT_TRUE(OpenLiveAdsVariant("hls/live_ads/discseq_1.m3u8", 1));
  ASSERT_EQ(tree->m_periods.size(), 3);

  RunManifestUpdate("hls/live_ads/discseq_2.m3u8");
  ASSERT_EQ(tree->m_periods.size(), 3);
  EXPECT_TRUE(Repr(tree->m_periods[0].get())->Timeline().IsEmpty()); // Cleared, in use

  // Period of discontinuity 1: s2 s3 (4 s), period of discontinuity 2: s4 s5 s6 (6 s)
  EXPECT_EQ(PERIOD_DURATION(tree->m_periods[1]) * 3, PERIOD_DURATION(tree->m_periods[2]) * 2);
  EXPECT_EQ(FirstSegUrl(tree->m_periods[2].get()), "https://foo.bar/s4.ts");
}

// EXT-X-DISCONTINUITY-SEQUENCE newer than all known periods (e.g. after missed updates):
// the segments of the unknown period are skipped up to the next discontinuity.
// The skipped part contains EXT-X-MAP after an AES-128 EXT-X-KEY.
TEST_F(HLSTreeTest, LiveDiscontinuitySequenceNotFound)
{
  ASSERT_TRUE(OpenLiveAdsVariant("hls/live_ads/notfound_1.m3u8", 1));
  ASSERT_EQ(tree->m_periods.size(), 2);
  PLAYLIST::CPeriod* inUse = tree->m_currentPeriod;

  RunManifestUpdate("hls/live_ads/notfound_2.m3u8");

  // The skipped EXT-X-MAP must not replace the init segment of the period in use
  ASSERT_TRUE(Repr(inUse)->GetInitSegment().has_value());
  EXPECT_EQ(Repr(inUse)->GetInitSegment()->url, "https://foo.bar/init0.mp4");

  // The next discontinuity gets a period with its segment and init segment
  PLAYLIST::CPeriod* last = tree->m_periods.back().get();
  EXPECT_EQ(last->GetSequence(), 6);
  EXPECT_EQ(FirstSegUrl(last), "https://foo.bar/s21.m4s");
  ASSERT_TRUE(Repr(last)->GetInitSegment().has_value());
  EXPECT_EQ(Repr(last)->GetInitSegment()->url, "https://foo.bar/init6.mp4");
}

// Live playlist with a server-side inserted ad (pattern of Twitch): the playlist starts with
// EXT-X-DISCONTINUITY and the ad, at the end of the ad an EXT-X-DISCONTINUITY comes before
// the first live segment exists (only EXT-X-TWITCH-PREFETCH follows it).
// Video and audio playlists are updated each, as in playback.
TEST_F(HLSTreeTest, LiveTrailingDiscontinuityWithoutSegments)
{
  ASSERT_TRUE(OpenLiveAdsVariant("hls/live_ads/preroll_1.m3u8", 2));

  // The leading discontinuity leaves the first period without segments, the ad is the second
  ASSERT_EQ(tree->m_periods.size(), 2);
  PLAYLIST::CPeriod* adPeriod = SwitchToNextPeriod(tree);
  ASSERT_NE(adPeriod, nullptr);
  EXPECT_EQ(adPeriod->GetSequence(), 1);

  // Trailing discontinuity: no period without segments, the ad segments stay
  RunManifestUpdate("hls/live_ads/preroll_2.m3u8");
  EXPECT_EQ(tree->m_periods.size(), 2);
  for (size_t adp = 0; adp < 2; ++adp)
    EXPECT_EQ(Repr(adPeriod, adp)->Timeline().GetSize(), 3);
  CheckPeriods(tree, 2, "preroll_2");

  RunManifestUpdate("hls/live_ads/preroll_3.m3u8");
  ASSERT_EQ(tree->m_periods.size(), 3);
  CheckPeriods(tree, 2, "preroll_3");

  // At the end of the ad, the next period is the live one, for video and audio
  PLAYLIST::CPeriod* livePeriod = SwitchToNextPeriod(tree);
  ASSERT_NE(livePeriod, nullptr);
  EXPECT_EQ(livePeriod->GetSequence(), 2);
  for (size_t adp = 0; adp < 2; ++adp)
    EXPECT_EQ(FirstSegUrl(livePeriod, adp), "https://foo.bar/live3.ts");

  RunManifestUpdate("hls/live_ads/preroll_4.m3u8");
  EXPECT_EQ(Repr(livePeriod)->Timeline().GetSize(), 3);
}

// Twitch has no EXT-X-DISCONTINUITY-SEQUENCE: when an ad and its discontinuities leave the
// playlist at once (MEDIA-SEQUENCE jumps), the counting from the first segment changes.
// Pre-roll, then a mid-roll of two ads: the live segments leave the playlist first, then
// MEDIA-SEQUENCE stays the same while the ads accumulate behind a leading discontinuity.
TEST_F(HLSTreeTest, LiveAdBreaksWithoutDiscontinuitySequence)
{
  ASSERT_TRUE(OpenLiveAdsVariant("hls/live_ads/preroll_1.m3u8", 2));
  ASSERT_NE(SwitchToNextPeriod(tree), nullptr); // Pre-roll ad
  RunManifestUpdate("hls/live_ads/preroll_2.m3u8");
  RunManifestUpdate("hls/live_ads/preroll_3.m3u8");
  PLAYLIST::CPeriod* live = SwitchToNextPeriod(tree);
  ASSERT_NE(live, nullptr);
  const uint32_t liveSeq = live->GetSequence();

  RunManifestUpdate("hls/live_ads/preroll_4.m3u8");
  RunManifestUpdate("hls/live_ads/preroll_5.m3u8"); // The ad left the playlist

  // The live period keeps its sequence number, the outdated periods are removed
  ASSERT_EQ(tree->m_periods.size(), 1);
  EXPECT_EQ(tree->m_periods[0].get(), live);
  EXPECT_EQ(live->GetSequence(), liveSeq);
  for (size_t adp = 0; adp < 2; ++adp)
    EXPECT_EQ(FirstSegUrl(live, adp), "https://foo.bar/live4.ts");

  RunManifestUpdate("hls/live_ads/midroll_1.m3u8"); // Trailing discontinuity
  EXPECT_EQ(tree->m_periods.size(), 1);

  // The update that brings a period, then the switch to it
  struct
  {
    std::vector<std::string> updates;
    std::string firstSeg;
  } steps[] = {{{"midroll_2"}, "ad8.ts"},
               {{"midroll_3", "midroll_4"}, "ad11.ts"},
               {{"midroll_5", "midroll_6"}, "live14.ts"}};
  for (size_t i = 0; i < std::size(steps); ++i)
  {
    SCOPED_TRACE(steps[i].firstSeg);
    for (const std::string& file : steps[i].updates)
    {
      RunManifestUpdate("hls/live_ads/" + file + ".m3u8");
      CheckPeriods(tree, 2, file);
    }
    PLAYLIST::CPeriod* next = SwitchToNextPeriod(tree);
    ASSERT_NE(next, nullptr);
    EXPECT_EQ(next->GetSequence(), liveSeq + 1 + i);
    for (size_t adp = 0; adp < 2; ++adp)
      EXPECT_EQ(FirstSegUrl(next, adp), "https://foo.bar/" + steps[i].firstSeg);
  }

  // The ads left the playlist: only the live period stays, with its sequence number
  PLAYLIST::CPeriod* liveAgain = tree->m_currentPeriod;
  RunManifestUpdate("hls/live_ads/midroll_7.m3u8");
  ASSERT_EQ(tree->m_periods.size(), 1);
  EXPECT_EQ(tree->m_periods[0].get(), liveAgain);
  EXPECT_EQ(liveAgain->GetSequence(), liveSeq + 3);
  EXPECT_EQ(FirstSegUrl(liveAgain), "https://foo.bar/live15.ts");
}

// Updates missed (e.g. network outage) right after an ad: all segments of the update are newer
// than the known ones, the playback continues with the newest period, outdated ones are removed
TEST_F(HLSTreeTest, LiveDiscontinuitySequenceAfterMissedUpdates)
{
  ASSERT_TRUE(OpenLiveAdsVariant("hls/live_ads/preroll_1.m3u8", 1));
  ASSERT_NE(SwitchToNextPeriod(tree), nullptr);
  for (const char* file : {"preroll_3", "midroll_1", "midroll_2", "midroll_6"})
    RunManifestUpdate(std::string("hls/live_ads/") + file + ".m3u8");
  ASSERT_GE(tree->m_periods.size(), 3);
  PLAYLIST::CPeriod* live = tree->m_periods.back().get();
  const uint32_t liveSeq = live->GetSequence();
  tree->m_currentPeriod = live;

  RunManifestUpdate("hls/live_ads/gap_1.m3u8");

  ASSERT_EQ(tree->m_periods.size(), 1);
  EXPECT_EQ(tree->m_periods[0].get(), live);
  EXPECT_EQ(live->GetSequence(), liveSeq);
  EXPECT_EQ(FirstSegUrl(live), "https://foo.bar/live30.ts");
}

// The discontinuity sequence is only taken from a known segment with the same number and time
TEST_F(HLSTreeTest, LiveDiscontinuitySequenceFromKnownSegment)
{
  ASSERT_TRUE(OpenLiveAdsVariant("hls/live_ads/preroll_1.m3u8", 1));
  ASSERT_NE(SwitchToNextPeriod(tree), nullptr);
  RunManifestUpdate("hls/live_ads/preroll_4.m3u8"); // Live period with live3 to live5
  auto* testTree = static_cast<HLSTestTree*>(tree);

  // Same segments, as after the ad left the playlist
  EXPECT_EQ(testTree->FindDiscSequenceInFile("hls/live_ads/preroll_5.m3u8", 4), 2);
  // Leading discontinuity before the ad: the parser counts it, one less
  EXPECT_EQ(testTree->FindDiscSequenceInFile("hls/live_ads/preroll_4.m3u8", 0), 0);
  // Same numbers, other times (numbering restarted): not determined
  EXPECT_EQ(testTree->FindDiscSequenceInFile("hls/live_ads/restart_1.m3u8", 4), std::nullopt);
}
