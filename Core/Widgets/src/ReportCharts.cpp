#include "Widgets/ReportCharts.h"
#include "Application/Theme.h"
#include "Attendance/AttendanceFormatter.h"
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QSpinBox>
#include <QToolTip>
#include <QVBoxLayout>
#include <functional>

using namespace Qt::StringLiterals;
using AttendanceFormatter::formatMinutes;

namespace {
    struct Sample
    {
        QDate date;
        int value = -1;
        bool incomplete = false;

        [[nodiscard]] QString description() const
        {
            const auto text = value < 0 ? u"无出勤"_s : formatMinutes(value);
            return text + (incomplete ? u"（含未结算或损坏记录）"_s : QString());
        }
    };

    // Daily points are raw minutes; monthly points always use monthly settlement.
    Sample sample(const MonthlyStatistics& stats, const int metric, const QDate date)
    {
        const int amount = metric == 0   ? stats.actualWorkMinutes
                           : metric == 1 ? stats.overtimeMinutes
                                         : stats.missingWorkMinutes;
        return { .date = date,
                 .value = stats.attendanceDays ? amount : -1,
                 .incomplete = stats.pendingDays > 0 || stats.unreadableDays > 0 };
    }

    Sample daily(const QDate date, const MonthlyReport& report, const int metric)
    {
        const auto day = report.days.constFind(date);
        if (day == report.days.cend()) {
            return { .date = date };
        }
        if (!*day) {
            return { .date = date, .incomplete = true };
        }
        if ((*day)->record.state != RecordState::Complete) {
            return { .date = date, .incomplete = (*day)->record.state == RecordState::Pending };
        }
        const auto& work = (*day)->rawWork;
        return { .date = date,
                 .value = metric == 0   ? work.actualWorkMinutes
                          : metric == 1 ? work.overtimeMinutes
                                        : work.missingWorkMinutes };
    }

    class Plot final : public QWidget {
        struct Hit
        {
            QRect bounds;
            QDate date;
            QString label;
        };

        QList<Hit> m_hits;

    public:
        QList<Sample> series, reference;
        bool heat = false;
        bool year = false;
        std::function<void(int)> openMonth;

    protected:
        void mouseMoveEvent(QMouseEvent* event) override
        {
            for (const auto& hit : std::as_const(m_hits)) {
                if (hit.bounds.contains(event->pos())) {
                    QToolTip::showText(event->globalPosition().toPoint(), hit.label, this, hit.bounds);
                    return;
                }
            }
            QToolTip::hideText();
        }

        void mousePressEvent(QMouseEvent* event) override
        {
            if (event->button() != Qt::LeftButton || !(year || heat)) {
                return;
            }
            for (const auto& hit : std::as_const(m_hits)) {
                if (hit.bounds.contains(event->pos()) && hit.date.isValid()) {
                    openMonth(hit.date.month());
                    return;
                }
            }
        }

        void paintEvent(QPaintEvent*) override
        {
            m_hits.clear();
            QPainter p(this);
            p.fillRect(rect(), palette().base());
            p.setPen(palette().text().color());
            if (series.isEmpty()) {
                return;
            }
            int maxValue = 1;
            for (const auto& point : std::as_const(series)) {
                maxValue = qMax(maxValue, point.value);
            }
            for (const auto& point : std::as_const(reference)) {
                maxValue = qMax(maxValue, point.value);
            }
            const auto accent = palette().highlight().color();
            const auto neutral = palette().placeholderText().color();
            const auto warning = AttendanceTheme::attendanceForeground(palette(), AttendanceTheme::DayTone::Pending);
            if (heat) {
                const int offset = series.first().date.dayOfWeek() - 1;
                const int columns = (offset + int(series.size()) + 6) / 7;
                const int side = qMax(3, qMin((width() - 38) / columns, (height() - 38) / 7));
                const int left = (width() - side * columns + 30) / 2, top = (height() - 7 * side + 18) / 2;
                for (int r = 0; r < 7; r += 2) {
                    p.drawText(QRect(0, top + r * side - 9, left - 4, side + 18),
                               Qt::AlignRight | Qt::AlignVCenter,
                               QString(u"一二三四五六日"_s[r]));
                }
                for (int i = 0; i < series.size(); ++i) {
                    const auto& s = series.at(i);
                    QRect tile(left + ((offset + i) / 7) * side, top + ((offset + i) % 7) * side, side - 1, side - 1);
                    if (s.date.day() == 1) {
                        p.drawText(QRect(tile.x() - 5, top - 24, 32, 20),
                                   Qt::AlignCenter,
                                   u"%1月"_s.arg(s.date.month()));
                    }
                    auto color = accent;
                    color.setAlpha(50 + 205 * qMax(s.value, 0) / maxValue);
                    p.fillRect(tile, s.incomplete ? warning : s.value < 0 ? palette().alternateBase().color() : color);
                    m_hits.append({ tile, s.date, s.date.toString(Qt::ISODate) + u" · " + s.description() });
                }
                return;
            }
            // Four whole-minute or whole-hour ticks keep small deficits distinct.
            const int unit = maxValue <= 120 ? 1 : maxValue <= 240 ? 30 : 60;
            const int interval = ((maxValue + 4 * unit - 1) / (4 * unit)) * unit;
            maxValue = 4 * interval;
            const int base = height() - 30, h = base - 24;
            const double step = (width() - 60) / double(series.size());
            for (int i = 0; i <= 4; ++i) {
                const int y = base - h * i / 4;
                p.setPen(palette().mid().color());
                p.drawLine(48, y, width() - 8, y);
                p.setPen(palette().text().color());
                p.drawText(QRect(0, y - 10, 44, 20),
                           Qt::AlignVCenter | Qt::AlignRight,
                           unit == 1 ? QString::number(interval * i) + u'm'
                                     : QString::number(interval * i / 60.0, 'f', interval % 60 ? 1 : 0) + u'h');
            }
            for (int i = 0; i < series.size(); ++i) {
                const auto& s = series.at(i);
                const auto& other = reference.at(i);
                const int x = 48 + qRound(step * (i + 0.5));
                const double w = step * 0.33;
                auto bar = [&](const Sample& v, const double start, QColor color) {
                    const double size = qMax(1.5, v.value * h / double(maxValue));
                    if (v.value >= 0) {
                        p.fillRect(QRectF(start, base - size, w, size), color);
                    }
                    if (v.incomplete) {
                        p.fillRect(QRectF(start, base - size - 5, w, 3), warning);
                    }
                };
                bar(s, x - w - 1, accent);
                bar(other, x + 1, neutral);
                if (year || i % 2 == 0 || step > 24) {
                    p.drawText(QRect(x - 15, base + 3, 30, 24), Qt::AlignCenter, QString::number(i + 1));
                }
                const auto fmt = year ? u"yyyy-MM"_s : u"yyyy-MM-dd"_s;
                QString tip;
                for (const auto& point : { s, other }) {
                    if (point.date.isValid()) {
                        tip += point.date.toString(fmt) + u" · " + point.description() + u'\n';
                    }
                }
                m_hits.append({ QRect(x - int(step / 2), 0, qCeil(step), height()), s.date, tip.trimmed() });
            }
        }
    };
} // namespace

void ReportCharts::open(QWidget* parent,
                        const QDate month,
                        const AttendanceSettings::GlobalSettings& settings,
                        const bool annual)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(u"趋势分析与年度考勤热力图"_s);
    dialog.resize(790, 470);
    auto* layout = new QVBoxLayout(&dialog);
    auto* row = new QHBoxLayout();
    layout->addLayout(row);
    const auto combo = [&](const QString& name, const QStringList& items) {
        auto* box = new QComboBox();
        box->setObjectName(name);
        box->addItems(items);
        row->addWidget(box);
        return box;
    };
    auto* mode = combo(u"chartMode"_s, { u"月度趋势"_s, u"年度趋势"_s, u"年度热力图"_s });
    mode->setCurrentIndex(annual ? 1 : 0);
    const auto selector = [&](const int initial) {
        auto* box = new QSpinBox();
        box->setRange(1, 9999);
        box->setValue(initial);
        box->setKeyboardTracking(false);
        box->setSuffix(u" 年"_s);
        row->addWidget(box);
        return box;
    };
    auto* year = selector(month.year());
    auto* period = combo(u"chartMonth"_s, { });
    for (int i = 1; i <= 12; ++i) {
        period->addItem(u"%1月"_s.arg(i));
    }
    period->setCurrentIndex(month.month() - 1);
    auto* metric = combo(u"chartMetric"_s, { u"实际工时"_s, u"加班"_s, u"缺口"_s });
    row->addStretch();
    auto* baseline = combo(u"chartBaseline"_s, { u"上年同期"_s, u"上期"_s, u"指定年份"_s });
    auto* custom = selector(qMax(month.year() - 1, 1));
    auto* summary = new QLabel();
    summary->setWordWrap(true);
    summary->setObjectName(u"chartSummary"_s);
    layout->addWidget(summary);
    auto* plot = new Plot();
    plot->setObjectName(u"reportPlot"_s);
    plot->setMouseTracking(true);
    plot->setMinimumSize(450, 160);
    layout->addWidget(plot, 1);
    auto* legend = new QLabel();
    legend->setWordWrap(true);
    layout->addWidget(legend);
    QMap<int, RecordRange> cache;
    const auto report = [&](const QDate first) {
        const auto y = first.year();
        if (!cache.contains(y)) {
            cache.insert(
                y,
                AttendanceSettings::loadRange(QSettings { }, QDate(y, 1, 1), QDate(y, 12, 31), settings.schedule));
        }
        return AttendanceStatistics::buildMonthlyReport(first, *cache.constFind(y), settings.monthlyRules());
    };
    const auto refresh = [&] {
        plot->year = mode->currentIndex() == 1;
        plot->heat = mode->currentIndex() == 2;
        const bool monthly = !plot->year && !plot->heat;
        period->setVisible(monthly);
        baseline->setVisible(!plot->heat);
        custom->setVisible(!plot->heat && baseline->currentIndex() == 2);
        const QDate first(year->value(), monthly ? period->currentIndex() + 1 : 1, 1);
        const QDate prior = baseline->currentIndex() == 2              ? QDate(custom->value(), first.month(), 1)
                            : baseline->currentIndex() == 1 && monthly ? first.addMonths(-1)
                                                                       : first.addYears(-1);
        const int field = metric->currentIndex();
        plot->series.clear();
        plot->reference.clear();
        QList<MonthlyStatistics> current, previous;
        for (int i = 0; i < (monthly ? 1 : 12); ++i) {
            const auto a = report(first.addMonths(i));
            const auto b = !plot->heat && prior.year() > 0 ? report(prior.addMonths(i)) : MonthlyReport { };
            current.append(a.totals);
            previous.append(b.totals);
            if (plot->year) {
                plot->series.append(sample(a.totals, field, a.month));
                plot->reference.append(sample(b.totals, field, b.month));
            }
            else {
                for (int d = 1; d <= qMax(a.month.daysInMonth(), b.month.daysInMonth()); ++d) {
                    plot->series.append(daily(QDate(a.month.year(), a.month.month(), d), a, field));
                    if (!plot->heat) {
                        plot->reference.append(daily(QDate(b.month.year(), b.month.month(), d), b, field));
                    }
                }
            }
        }
        const auto a = sample(AttendanceStatistics::sumMonths(current), field, first);
        const auto b = sample(AttendanceStatistics::sumMonths(previous), field, prior);
        const auto fmt = monthly ? u"yyyy-MM"_s : u"yyyy"_s;
        QString label = first.toString(fmt) + u"  " + metric->currentText() + u"  " + a.description();
        if (plot->heat) {
            label += u" · %1 天"_s.arg(plot->series.size());
        }
        else if (prior.year() > 0) {
            label += u"    对比 " + prior.toString(fmt) + u"  " + b.description();
            if (a.value >= 0 && b.value >= 0) {
                label += u"    差额 " + (a.value > b.value ? u"+"_s : QString()) + formatMinutes(a.value - b.value);
            }
        }
        summary->setText(label);
        plot->setAccessibleName(label);
        legend->setText((plot->heat ? u"由浅至深表示当日时长，灰色无出勤，红色为待下班或损坏。点击方格查看当月。"_s
                                    : u"左侧彩色为本期，右侧灰色为对比期。红点表示待下班或损坏。悬停查看数值。"_s) +
                        u"\n每日图形为抵扣前值，月、年合计按月结算。未结束的期间仅含已完成记录。");
        plot->update();
    };
    plot->openMonth = [&](const int m) {
        period->setCurrentIndex(m - 1);
        mode->setCurrentIndex(0);
    };
    for (auto* field : { period, metric, baseline, mode }) {
        QObject::connect(field, &QComboBox::currentIndexChanged, &dialog, refresh);
    }
    for (auto* field : { year, custom }) {
        QObject::connect(field, &QSpinBox::valueChanged, &dialog, refresh);
    }
    refresh();
    dialog.exec();
}
