#include "Widgets/RecordSearch.h"
#include "Settings/AttendanceSettings.h"
#include <QComboBox>
#include <QDateEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

QDate RecordSearch::choose(QWidget* parent, int year, const WorkSchedule& schedule)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(u"搜索备注与标签"_s);
    dialog.resize(630, 440);
    auto* layout = new QVBoxLayout(&dialog);
    auto* line = new QHBoxLayout();
    auto* text = new QLineEdit();
    text->setPlaceholderText(u"输入备注或标签关键词"_s);
    text->setObjectName(u"searchText"_s);
    text->setClearButtonEnabled(true);
    line->addWidget(text, 1);
    auto* tag = new QComboBox();
    tag->addItem(u"全部标签"_s);
    tag->setMaximumWidth(190);
    line->addWidget(tag);
    layout->addLayout(line);
    auto* range = new QHBoxLayout();
    const auto dateEdit = [&](QDate date) {
        auto* editor = new QDateEdit();
        editor->setDateRange(QDate(1, 1, 1), QDate(9999, 12, 31));
        editor->setDate(date);
        editor->setDisplayFormat(u"yyyy-MM-dd"_s);
        editor->setCalendarPopup(true);
        range->addWidget(editor);
        return editor;
    };
    auto* first = dateEdit(QDate(year, 1, 1));
    range->addWidget(new QLabel(u"至"_s));
    auto* last = dateEdit(QDate(year, 12, 31));
    auto* all = new QPushButton(u"全部年份"_s);
    range->addWidget(all);
    layout->addLayout(range);
    auto* table = new QTableWidget(0, 3);
    table->setHorizontalHeaderLabels({ u"日期"_s, u"备注"_s, u"标签"_s });
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->verticalHeader()->hide();
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table->setAlternatingRowColors(true);
    layout->addWidget(table, 1);
    auto* status = new QLabel();
    layout->addWidget(status);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Open | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Open)->setText(u"定位并编辑"_s);
    buttons->button(QDialogButtonBox::Cancel)->setText(u"取消"_s);
    layout->addWidget(buttons);
    QSettings store;
    QMap<QDate, DayDetails> records;
    QSet<QString> tags;
    int unreadable = 0;
    for (const auto& key : store.childGroups()) {
        const auto date = QDate::fromString(key, Qt::ISODate);
        if (!date.isValid() || date.toString(Qt::ISODate) != key) {
            continue;
        }
        const auto record = AttendanceSettings::loadRecord(store, date, schedule);
        if (!record) {
            if (record.error() == AttendanceSettings::RecordReadError::Corrupt) {
                ++unreadable;
            }
            continue;
        }
        const auto& details = record->details;
        if (details.note.isEmpty() && details.tags.isEmpty()) {
            continue;
        }
        records.insert(date, details);
        for (const auto& name : details.tags) {
            tags.insert(name);
        }
    }
    auto names = tags.values();
    names.sort(Qt::CaseInsensitive);
    tag->addItems(names);
    const auto refresh = [&] {
        table->setRowCount(0);
        const auto query = text->text().trimmed();
        for (auto it = records.cend(); it != records.cbegin();) {
            --it;
            if (it.key() < first->date() || it.key() > last->date() ||
                (tag->currentIndex() > 0 && !it->tags.contains(tag->currentText()))) {
                continue;
            }
            const auto joined = it->tags.join(u"、"_s);
            if (!it->note.contains(query, Qt::CaseInsensitive) && !joined.contains(query, Qt::CaseInsensitive)) {
                continue;
            }
            const int r = table->rowCount();
            table->insertRow(r);
            table->setItem(r, 0, new QTableWidgetItem(it.key().toString(Qt::ISODate)));
            table->setItem(r, 1, new QTableWidgetItem(it->note));
            table->setItem(r, 2, new QTableWidgetItem(joined));
            table->item(r, 1)->setToolTip(it->note.toHtmlEscaped());
        }
        if (table->rowCount()) {
            table->selectRow(0);
        }
        buttons->button(QDialogButtonBox::Open)->setEnabled(table->rowCount() > 0);
        status->setText(first->date() > last->date()
                            ? u"开始日期不能晚于结束日期"_s
                            : u"找到 %1 天 · 全部年份中有 %2 天损坏未检索"_s.arg(table->rowCount()).arg(unreadable));
    };
    QObject::connect(first, &QDateEdit::dateChanged, &dialog, refresh);
    QObject::connect(last, &QDateEdit::dateChanged, &dialog, refresh);
    QObject::connect(text, &QLineEdit::textChanged, &dialog, refresh);
    QObject::connect(tag, &QComboBox::currentIndexChanged, &dialog, refresh);
    QObject::connect(all, &QPushButton::clicked, &dialog, [&] {
        first->setDate(first->minimumDate());
        last->setDate(last->maximumDate());
    });
    QObject::connect(table, &QTableWidget::itemActivated, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    refresh();
    if (dialog.exec() != QDialog::Accepted || table->currentRow() < 0) {
        return { };
    }
    return QDate::fromString(table->item(table->currentRow(), 0)->text(), Qt::ISODate);
}
