#include "station-label.h"
#include "subtitle-track.h"

#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace {

void expect(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

}

int wmain(int argc, wchar_t** argv) {
    try {
        expect(argc == 2, "Pass the generated subtitle track.");
        using radio_subtitles::SubtitleKind;
        expect(std::string_view(radio_subtitles::stationName(0x8AA15692)) == "洞若观火",
               "WKTT should use the in-game simplified Chinese name without a category prefix.");
        expect(std::string_view(radio_subtitles::stationName(0)).empty(),
               "Unknown stations should leave the title blank.");
        const auto catalog = radio_subtitles::loadSubtitleCatalog(argv[1]);
        const auto& realCues = catalog.at(0xD9D6CBD1).cues;
        const auto& episodeTrack = catalog.at(0x13EE0A98);
        const auto& episode47 = episodeTrack.cues;
        expect(realCues.size() == 97 && episode47.size() == 250, "Both subtitle tracks should be present.");
        const auto* podcastOpening = radio_subtitles::cueAt(episode47, 1.0);
        expect(podcastOpening && podcastOpening->kind == SubtitleKind::Podcast &&
               podcastOpening->startMs == 160 && podcastOpening->endMs == 3120,
               "The opening of episode 47 did not match.");
        expect(!radio_subtitles::cueAt(episode47, 840.0), "Unexpected cue after the episode subtitles.");
        if (!episodeTrack.title.empty()) {
            expect(episodeTrack.title == "罪恶城真实故事" && episodeTrack.description == "第047集：卡米拉·富恩特斯",
                   "Expected the in-game Chinese podcast title and episode.");
        }

        expect(episodeTrack.program=="Vice City True Stories" && episodeTrack.episode.starts_with("Episode #047") &&
               podcastOpening->original.starts_with("They say Los Santos"), "Missing original podcast text.");
        std::istringstream originalSample("0x12345678\t1000\t2000\tHola\t@raw\tHola\t@music\n");
        const auto original=radio_subtitles::readSubtitleCatalog(originalSample).at(0x12345678).cues.front();
        expect(original.sourceOnly && original.original=="Hola", "Original-only cue lost.");
        const auto podcastLine = radio_subtitles::cueWindowAt(episodeTrack, 1.0);
        expect(!podcastLine.previous && podcastLine.current == &episode47[0] && !podcastLine.next &&
               podcastLine.highlighted, "Podcasts should only show the active line.");
        expect(!radio_subtitles::cueWindowAt(episodeTrack, 0.0).current,
               "A podcast should not preview a future line.");
        expect(!radio_subtitles::cueWindowAt(episodeTrack, 840.0).current,
               "A podcast should clear the caption after speech ends.");

        const auto* first = radio_subtitles::cueAt(realCues, 73.3556);
        const auto* second = radio_subtitles::cueAt(realCues, 90.0756);
        expect(first && first->startMs == 72780 && first->endMs == 74780, "The first observed position did not match.");
        expect(second && second->startMs == 88880 && second->endMs == 91320, "The second observed position did not match.");
        expect(first->text.starts_with("手") && second->text.starts_with("这"), "Expected UTF-8 Chinese text.");
        expect(!radio_subtitles::cueAt(realCues, 0.0), "A cue appeared before the first line.");
        expect(!radio_subtitles::cueAt(realCues, 1000.0), "A cue appeared after the track ended.");

        const auto* sharedAdvert = radio_subtitles::cueAt(catalog.at(0xE69DA8D0).cues, 0.5);
        expect(sharedAdvert && sharedAdvert->startMs == 280 && sharedAdvert->endMs == 1200,
               "The newly mapped shared advert did not match.");
        const auto* wkttTalk = radio_subtitles::cueAt(catalog.at(0xA69B0643).cues, 1.0);
        expect(wkttTalk && wkttTalk->startMs == 800 && wkttTalk->endMs == 4800,
               "The newly mapped WKTT segment did not match.");
        const auto* rapRadio = radio_subtitles::cueAt(catalog.at(0xB640853A).cues, 3.0);
        expect(rapRadio && rapRadio->startMs == 1960 && rapRadio->endMs == 4840,
               "The newly mapped Vice City Rap Radio segment did not match.");

        const auto* vault = radio_subtitles::cueAt(catalog.at(0xBFDB2016).cues, 11.0);
        expect(vault && vault->startMs == 10480 && vault->endMs == 13000 && vault->kind == SubtitleKind::Radio,
               "The Vault long mix did not match.");
        const auto* worldwide = radio_subtitles::cueAt(catalog.at(0x248A04D7).cues, 4.0);
        expect(worldwide && worldwide->startMs == 3440 && worldwide->endMs == 6080,
               "Worldwide FM long mix did not match.");
        const auto* containerVariant = radio_subtitles::cueAt(catalog.at(0x9F0BC23A).cues, 1.0);
        expect(containerVariant && containerVariant->startMs == 240 && containerVariant->endMs == 2000,
               "The correct bank variant of the shared stream did not match.");

        const auto& musicTrack = catalog.at(0x04C3615C);
        const auto& lyrics = musicTrack.cues;
        if (!musicTrack.title.empty()) {
            expect(musicTrack.title == "We Rock" && musicTrack.description == "DIO / BLACK SABBATH",
                   "Expected the song title and artist from the music database.");
        }
        expect(!radio_subtitles::cueAt(lyrics, 28.049), "Lyrics appeared before the first line of We Rock.");
        const auto* firstLyric = radio_subtitles::cueAt(lyrics, 29.0);
        expect(firstLyric && firstLyric->startMs == 28050 && firstLyric->endMs == 30510,
               "The first line of We Rock did not match.");
        expect(firstLyric->kind == SubtitleKind::Music && firstLyric->text.ends_with(" ♪"),
               "Song lyrics should have a music type and show a musical note.");
        expect(!first->text.ends_with("♪"), "Spoken radio should keep its original subtitle.");
        const auto musicWindow = radio_subtitles::cueWindowAt(musicTrack, 29.0);
        const auto radioWindow = radio_subtitles::cueWindowAt(catalog.at(0xD9D6CBD1), 73.3556);
        expect(!musicWindow.previous && musicWindow.current == &lyrics[0] && musicWindow.next == &lyrics[1],
               "The first music line should have only a following neighbor.");
        expect(!radioWindow.previous && radioWindow.current == first && !radioWindow.next,
               "Ordinary radio should show just the active line.");
        const auto& bonded = catalog.at(0x61329FB5);
        const auto beforeLyrics = radio_subtitles::cueWindowAt(bonded, 15.0);
        const auto inLyrics = radio_subtitles::cueWindowAt(bonded, 33.0);
        const auto gap = radio_subtitles::cueWindowAt(bonded, 38.0, inLyrics);
        const auto afterGap = radio_subtitles::cueWindowAt(bonded, 42.0, gap);
        expect(!beforeLyrics.previous && !beforeLyrics.current && !beforeLyrics.next && !beforeLyrics.highlighted,
               "The first lyric should only appear when it starts.");
        expect(inLyrics.current && !inLyrics.previous, "Joining a song must leave the unseen previous row empty.");
        expect(inLyrics.highlighted && !gap.highlighted && gap.current == inLyrics.current &&
               gap.next == inLyrics.next, "A lyric gap must retain context while dimming the active row.");
        expect(afterGap.highlighted && afterGap.current == gap.next && afterGap.previous == gap.current,
               "The next lyric must move up into the active row after a gap.");
        const auto longGap = radio_subtitles::cueWindowAt(bonded, 140.0);
        expect(!longGap.highlighted && longGap.current && longGap.current->endMs == 108520 &&
               longGap.next && longGap.next->startMs == 168490, "A long gap should preserve dim lyrics.");

        const auto& repeatedTrack = catalog.at(0x16697548);
        const auto repeatedFirst = radio_subtitles::cueWindowAt(repeatedTrack, 2.0);
        const auto repeatedSecond = radio_subtitles::cueWindowAt(repeatedTrack, 5.0, repeatedFirst);
        expect(repeatedFirst.current == &repeatedTrack.cues[0] && repeatedFirst.next == repeatedSecond.current &&
               repeatedSecond.current == &repeatedTrack.cues[1] && repeatedSecond.previous == repeatedFirst.current &&
               repeatedFirst.current->text == repeatedSecond.current->text,
               "Repeated lyrics in distinct time intervals should stay visible.");
        const auto distinctLyric = radio_subtitles::cueWindowAt(repeatedTrack, 9.0, repeatedSecond);
        const auto sameDistinctLyric = radio_subtitles::cueWindowAt(repeatedTrack, 9.1, distinctLyric);
        expect(distinctLyric.previous == repeatedSecond.current && sameDistinctLyric.previous == distinctLyric.previous,
               "A distinct previous lyric should stay visible while the current lyric plays.");

        const auto& instrumentalTrack = catalog.at(0x3546228F);
        const auto* instrumental = radio_subtitles::cueAt(instrumentalTrack.cues, 5.0);
        if (instrumentalTrack.instrumental) {
            const auto pureMusic = radio_subtitles::cueWindowAt(instrumentalTrack, 5.0);
            expect(!pureMusic.previous && !pureMusic.current && !pureMusic.next,
                   "Instrumental placeholders should be represented in the heading only.");
        }
        expect(instrumental && instrumental->kind == SubtitleKind::Music && !instrumental->text.ends_with("♪"),
               "Instrumental cues should keep the music type without a lyric marker.");
        const auto& instrumentalWithoutCues = catalog.at(0x2E2E5A90);
        expect(instrumentalWithoutCues.instrumental && instrumentalWithoutCues.cues.empty(),
               "Pure music with no lyric cues should retain its label.");
        const auto& wordlessTrack = catalog.at(0x061D4A50);
        const auto& trackWithWordlessSection = catalog.at(0x19B5FC7F);
        expect(wordlessTrack.instrumental && wordlessTrack.cues.empty(),
               "A track containing only wordless vocal notes should show the pure music label.");
        expect(!trackWithWordlessSection.instrumental &&
               !radio_subtitles::cueAt(trackWithWordlessSection.cues, 79.0) &&
               radio_subtitles::cueAt(trackWithWordlessSection.cues, 99.0),
               "Filter wordless vocal notes while keeping the sung lyrics.");
        const auto* digitOnlyHashLyric = radio_subtitles::cueAt(catalog.at(0x14481456).cues, 7.0);
        expect(digitOnlyHashLyric && digitOnlyHashLyric->startMs == 6560 && digitOnlyHashLyric->endMs == 9813,
               "The first line of Gass did not match its digit-only hexadecimal hash.");

        std::istringstream sample("1000\t4000\tEarlier\n2000\t3000\tLater\n");
        const auto legacyCatalog = radio_subtitles::readSubtitleCatalog(sample);
        const auto& cues = legacyCatalog.at(0xD9D6CBD1).cues;
        expect(cues[0].kind == SubtitleKind::Radio, "Older subtitle tables should keep the radio title.");
        expect(radio_subtitles::cueAt(cues, 1.0) == &cues[0], "The cue start should be inclusive.");
        expect(radio_subtitles::cueAt(cues, 2.5) == &cues[1], "The later overlapping cue should win.");
        expect(radio_subtitles::cueAt(cues, 3.0) == &cues[0], "A cue should expire exactly at its end.");
        expect(!radio_subtitles::cueAt(cues, 4.0), "The final cue should expire.");

        std::istringstream metadataSample(
            "@track\t0x12345678\tExample title\tExample description\t@instrumental\n"
            "0x12345678\t1000\t2000\tExample caption\t@music\n");
        const auto metadataCatalog = radio_subtitles::readSubtitleCatalog(metadataSample);
        const auto& metadataTrack = metadataCatalog.at(0x12345678);
        expect(metadataTrack.title == "Example title" && metadataTrack.description == "Example description" &&
               metadataTrack.instrumental && metadataTrack.cues[0].text == "Example caption",
               "Track metadata, instrumental status and subtitles must remain separate.");

        std::cout << "Checked " << realCues.size() << " WKTT cues and " << episode47.size()
                  << " episode 47 cues, new station segments, music timestamps, UTF-8 and timeline boundaries across "
                  << catalog.size() << " tracks.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
