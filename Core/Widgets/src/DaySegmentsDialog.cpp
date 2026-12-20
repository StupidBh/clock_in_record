#include "Widgets/DaySegmentsDialog.h"
#include "Application/Theme.h"
#include "Attendance/AttendanceFormatter.h"
#include "Attendance/WorkTimeCalculator.h"
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QTabWidget>
#include <QTimeEdit>
#include <QVBoxLayout>
#include <functional>

using namespace Qt::StringLiterals;

namespace {
    QTime clockTime(const int minute)
    {
        return QTime(0, 0).addSecs(minute * 60);
    }

    int minute(const QTime t)
    {
        return t.msecsSinceStartOfDay() / 60000;
    }

    class Intervals final : public QWidget {
        struct Row
        {
            QWidget* widget;
            QTimeEdit* start;
            QCheckBox* startTomorrow;
            QTimeEdit* end;
            QCheckBox* endTomorrow;
            QPushButton* remove;

            [[nodiscard]] int from() const { return minute(start->time()) + (startTomorrow->isChecked() ? 1440 : 0); }

            [[nodiscard]] int to() const { return minute(end->time()) + (endTomorrow->isChecked() ? 1440 : 0); }
        };

    public:
        Intervals(const AttendanceRecord& draft, const bool work) :
            m_work(work),
            m_pending(work && draft.state == RecordState::Pending),
            m_default(minute(draft.schedule.workStartTime))
        {
            auto* layout = new QVBoxLayout(this);
            auto* add = new QPushButton(work ? u"＋ 添加工作时段"_s : u"＋ 添加部分请假"_s);
            add->setObjectName(work ? u"addShift"_s : u"addLeave"_s);
            layout->addWidget(add, 0, Qt::AlignLeft);
            auto* scroll = new QScrollArea();
            scroll->setWidgetResizable(true);
            auto* body = new QWidget();
            m_stack = new QVBoxLayout(body);
            m_stack->setAlignment(Qt::AlignTop);
            scroll->setWidget(body);
            layout->addWidget(scroll);
            const auto spans = work ? AttendanceRecords::punchIntervals(draft) : draft.details.leave;
            for (const auto span : spans) {
                append(span);
            }
            connect(add, &QPushButton::clicked, this, [this, scroll] {
                if (m_rows.size() >= DayDetails::MaxIntervals + (m_work ? 1 : 0)) {
                    return;
                }
                int from = m_rows.isEmpty() ? m_default : m_rows.last().to();
                if (m_pending) {
                    auto& last = m_rows.last();
                    from = qMin(2878, last.from() + 120);
                    last.end->setTime(clockTime(from));
                    last.endTomorrow->setChecked(from >= 1440);
                }
                from = qMin(m_work ? 2878 : 1438, from + (m_work ? 30 : 0));
                append({ from, qMin(m_work ? 2879 : 1439, from + 60) });
                scroll->ensureWidgetVisible(m_rows.last().widget);
                m_rows.last().start->setFocus();
                changed();
            });
        }

        QList<MinuteRange> values() const
        {
            QList<MinuteRange> result;
            for (const auto& row : m_rows) {
                result.append({ row.from(), row.to() });
            }
            return result;
        }

        std::function<void()> changed = [] {
        };

    private:
        void refresh()
        {
            for (auto& row : m_rows) {
                const bool open = m_pending && &row == &m_rows.last();
                row.end->setVisible(!open);
                row.endTomorrow->setVisible(m_work && !open);
                row.startTomorrow->setVisible(m_work && (&row != &m_rows.first() || row.startTomorrow->isChecked()));
                row.remove->setEnabled(!m_work || m_rows.size() > 1);
                row.widget->findChild<QLabel*>()->setText(open ? u"→ 待下班"_s : u"→"_s);
            }
        }

        void append(const MinuteRange span)
        {
            auto* widget = new QWidget();
            auto* line = new QHBoxLayout(widget);
            line->setContentsMargins(0, 0, 0, 0);
            const auto time = [&](const int value, const QString& name) {
                auto* edit = new QTimeEdit(clockTime(value));
                edit->setObjectName((m_work ? u"shift"_s : u"leave"_s) + name);
                edit->setDisplayFormat(u"HH:mm"_s);
                edit->setAccessibleName(name == u"Start" ? u"开始时间"_s : u"结束时间"_s);
                line->addWidget(edit, 1);
                connect(edit, &QTimeEdit::timeChanged, this, [this] { changed(); });
                return edit;
            };
            const auto tomorrow = [&](const int value) {
                auto* box = new QCheckBox(u"次日"_s);
                box->setChecked(value >= 1440);
                line->addWidget(box);
                connect(box, &QCheckBox::toggled, this, [this] { changed(); });
                return box;
            };
            auto* start = time(span.start, u"Start"_s);
            auto* first = tomorrow(span.start);
            line->addWidget(new QLabel());
            auto* end = time(span.end, u"End"_s);
            auto* last = tomorrow(span.end);
            auto* remove = new QPushButton(u"移除"_s);
            line->addWidget(remove);
            m_stack->addWidget(widget);
            m_rows.append({ widget, start, first, end, last, remove });
            connect(remove, &QPushButton::clicked, this, [this, widget] {
                m_rows.removeIf([widget](const Row& row) { return row.widget == widget; });
                widget->hide();
                widget->deleteLater();
                refresh();
                changed();
            });
            refresh();
        }

        bool m_work;
        bool m_pending;
        int m_default;
        QVBoxLayout* m_stack;
        QList<Row> m_rows;
    };

    class Timeline final : public QWidget {
    public:
        QList<MinuteRange> shifts, leave;

        void paintEvent(QPaintEvent*) override
        {
            QPainter painter(this);
            int limit = 1440;
            for (const auto span : shifts) {
                limit = qMax(limit, span.end);
            }
            const auto bar = [&](const MinuteRange span, const int y, const QColor& color) {
                painter.fillRect(QRectF(span.start * width() / double(limit),
                                        y,
                                        (span.end - span.start) * width() / double(limit),
                                        7),
                                 color);
            };
            bar({ 0, limit }, 0, palette().alternateBase().color());
            for (const auto span : shifts) {
                bar(span, 0, palette().highlight().color());
            }
            for (const auto span : leave) {
                bar(span, 9, AttendanceTheme::attendanceForeground(palette(), AttendanceTheme::DayTone::Short));
            }
        }
    };
} // namespace

std::optional<AttendanceRecord> DaySegmentsDialog::edit(QWidget* parent, AttendanceRecord draft)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(u"打卡时段、请假与备注"_s);
    dialog.resize(550, 460);
    auto* layout = new QVBoxLayout(&dialog);
    const bool marker = draft.state == RecordState::Marker;
    const bool pending = draft.state == RecordState::Pending;
    auto* tabs = new QTabWidget();
    auto* work = new Intervals(draft, true);
    auto* leave = new Intervals(draft, false);
    tabs->addTab(work, u"工作时段"_s);
    tabs->addTab(leave, u"部分请假"_s);
    layout->addWidget(tabs, 1);
    tabs->setVisible(!marker);
    auto* timeline = new Timeline();
    timeline->setFixedHeight(16);
    timeline->setToolTip(u"上排为打卡区间（不含未结束段），下排为部分请假。"_s);
    layout->addWidget(timeline);
    auto* form = new QFormLayout();
    auto* note = new QLineEdit(draft.details.note);
    auto* tags = new QLineEdit(draft.details.tags.join(u", "_s));
    note->setMaxLength(DayDetails::MaxNoteLength);
    tags->setPlaceholderText(
        u"逗号分隔，最多 %1 个，每个 %2 字"_s.arg(DayDetails::MaxTags).arg(DayDetails::MaxTagLength));
    note->setObjectName(u"note"_s);
    tags->setObjectName(u"tags"_s);
    form->addRow(u"备注"_s, note);
    form->addRow(u"标签"_s, tags);
    layout->addLayout(form);
    auto* info = new QLabel();
    info->setWordWrap(true);
    layout->addWidget(info);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto* apply = buttons->button(QDialogButtonBox::Ok);
    apply->setText(u"应用"_s);
    buttons->button(QDialogButtonBox::Cancel)->setText(u"取消"_s);
    layout->addWidget(buttons);
    const auto refresh = [&] {
        draft.details.note = note->text().trimmed();
        draft.details.tags.clear();
        QString error;
        for (const auto& tag : tags->text().replace(u'，', u',').split(u',')) {
            const auto name = tag.trimmed();
            if (!name.isEmpty() && !draft.details.tags.contains(name)) {
                draft.details.tags << name;
            }
            if (name.size() > DayDetails::MaxTagLength || draft.details.tags.size() > DayDetails::MaxTags) {
                error = u"标签最多 %1 个，每个最多 %2 字。"_s.arg(DayDetails::MaxTags).arg(DayDetails::MaxTagLength);
            }
        }
        auto spans = work->values();
        if (!marker) {
            draft.details.leave = leave->values();
            draft.details.gaps.clear();
            if (spans.first().start >= 1440) {
                error = u"首段须在当天开始，请调整记录日期。"_s;
            }
            draft.arrivalTime = clockTime(spans.first().start);
            for (int i = 1; i < spans.size(); ++i) {
                draft.details.gaps.append({ .start = spans[i - 1].end, .end = spans[i].start });
            }
            if (pending) {
                spans.removeLast();
            }
            else {
                draft.departureTime = clockTime(spans.last().end);
                draft.nextDay = spans.last().end >= 1440;
            }
            if (!AttendanceRecords::validIntervals(draft) ||
                (!pending && !WorkTimeCalculator::hasValidAttendanceRange(draft))) {
                error =
                    u"工作段须依次排列、间隔至少一分钟，首末跨度不超过 24 小时。请假须在标准时段内、不重叠，且不能全计加班。"_s;
            }
        }
        timeline->shifts = spans;
        timeline->leave = draft.details.leave;
        timeline->setVisible(!marker && error.isEmpty());
        timeline->update();
        const auto result = WorkTimeCalculator::calculateWorkTimeResult(draft);
        AttendanceTheme::setTone(*info, error.isEmpty() ? u"neutral" : u"warning");
        info->setText(!error.isEmpty() ? error
                      : marker         ? u"仅保存日期标注、备注与标签"_s
                      : pending        ? u"最后一段待下班，完成后结算"_s
                                       : u"实际 %1 · 有效请假 %2 · 缺口 %3"_s.arg(
                                             AttendanceFormatter::formatMinutes(result.actualWorkMinutes),
                                             AttendanceFormatter::formatMinutes(result.leaveMinutes),
                                             AttendanceFormatter::formatMinutes(result.missingWorkMinutes)));
        apply->setEnabled(error.isEmpty());
    };
    work->changed = leave->changed = refresh;
    QObject::connect(note, &QLineEdit::textChanged, &dialog, refresh);
    QObject::connect(tags, &QLineEdit::textChanged, &dialog, refresh);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    refresh();
    if (dialog.exec() != QDialog::Accepted) {
        return std::nullopt;
    }
    return draft;
}
