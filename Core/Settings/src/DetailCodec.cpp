#include "Settings/DetailCodec.h"
#include <QJsonArray>

using namespace Qt::StringLiterals;

namespace {
    QJsonArray encodeRanges(const QList<MinuteRange>& ranges)
    {
        QJsonArray result;
        for (const auto [start, end] : ranges) {
            result.append(QJsonArray { start, end });
        }
        return result;
    }

    QList<MinuteRange> decodeRanges(const QJsonArray& array)
    {
        QList<MinuteRange> result;
        for (const auto& range : array) {
            const auto pair = range.toArray();
            result.append({ .start = pair.at(0).toInt(), .end = pair.at(1).toInt() });
        }
        return result;
    }
} // namespace

QJsonObject DetailCodec::encode(const DayDetails& details)
{
    return { { u"gaps"_s, encodeRanges(details.gaps) },
             { u"leave"_s, encodeRanges(details.leave) },
             { u"note"_s, details.note },
             { u"tags"_s, QJsonArray::fromStringList(details.tags) } };
}

std::optional<DayDetails> DetailCodec::decode(const QJsonObject& object)
{
    DayDetails details;
    details.gaps = decodeRanges(object[u"gaps"_s].toArray());
    details.leave = decodeRanges(object[u"leave"_s].toArray());
    details.note = object[u"note"_s].toString();
    for (const auto& tag : object[u"tags"_s].toArray()) {
        details.tags.append(tag.toString());
    }
    if (object != encode(details)) {
        return std::nullopt;
    }
    return details;
}
