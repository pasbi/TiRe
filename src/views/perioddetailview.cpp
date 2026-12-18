#include "views/perioddetailview.h"

#include "application.h"
#include "callbackdelegate.h"
#include "combobox.h"
#include "commands/addremovecommand.h"
#include "commands/commands.h"
#include "commands/undostack.h"
#include "enumcombobox.h"
#include "intervalmodel.h"
#include "projectmodel.h"
#include "tableview.h"
#include "timerangeeditor.h"
#include "timesheet.h"
#include "views/perioddetailproxymodel.h"

#include <QApplication>
#include <QCompleter>
#include <QHeaderView>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QStyledItemDelegate>
#include <spdlog/spdlog.h>

namespace
{

void init_style_selected(QStyleOptionViewItem* option, const QModelIndex& index)
{
  if (option->state & QStyle::State_Selected) {
    option->font.setBold(true);
    option->font.setUnderline(true);
    // An interval without a project supplies neither role, and QVariant{}.value<QBrush>() is an
    // opaque black one -- which would paint black text on a black selection. Keep the palette's
    // own highlight colors in that case. The two are taken together because the foreground is
    // chosen to contrast with the background; mixing one with the palette's other loses that.
    const auto background = index.data(Qt::BackgroundRole);
    if (const auto foreground = index.data(Qt::ForegroundRole); background.isValid() && foreground.isValid()) {
      option->palette.setBrush(QPalette::Highlight, background.value<QBrush>());
      option->palette.setBrush(QPalette::HighlightedText, foreground.value<QBrush>());
    }
  }
}

/**
 * @brief @p text with its spaces made non-breaking, so that it stays on one line.
 *
 * The table wraps a cell at any space once its column is a pixel too narrow, and a column sized
 * to its content is exactly that close: how much room a style reserves around the text differs
 * between measuring a cell and laying it out, and on Windows a single date ended up on two lines.
 */
[[nodiscard]] QString unbreakable(QString text)
{
  return text.replace(QChar::Space, QChar::Nbsp);
}

void init_style_option(QStyleOptionViewItem* option, const QModelIndex& index, const Period::Type period_type)
{
  if (const auto data = index.data(Qt::DisplayRole); data.typeId() == qMetaTypeId<DatePair>()) {
    const auto& [begin, end] = qvariant_cast<DatePair>(data);
    using enum Period::Type;
    const auto format = period_type == Custom || period_type == Year ? "dd.MM." : "ddd, dd.";
    if (begin == end || !end.isValid()) {
      option->text = ::unbreakable(begin.toString(format));
    } else {
      // The one place a date cell may break: between its two dates.
      option->text =
          ::unbreakable(begin.toString(format) + " -") + QChar::LineSeparator + ::unbreakable(end.toString(format));
    }
  }
  ::init_style_selected(option, index);
}

class ROItemDelegate final : public QStyledItemDelegate
{
protected:
  void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override
  {
    QStyledItemDelegate::initStyleOption(option, index);
    ::init_style_selected(option, index);
  }
};

class CallbackItemDelegate final : public CallbackDelegate
{
public:
  using CallbackDelegate::CallbackDelegate;
  Period::Type period_type = Period::Type::Custom;

protected:
  void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override
  {
    CallbackDelegate::initStyleOption(option, index);
    ::init_style_option(option, index, period_type);
  }
};

class ProjectItemDelegate final : public QStyledItemDelegate
{
public:
  explicit ProjectItemDelegate(PeriodDetailProxyModel& proxy_model, QObject* parent = nullptr)
    : QStyledItemDelegate(parent), m_proxy_model(proxy_model)
  {
  }

  QWidget* createEditor(QWidget* const parent, const QStyleOptionViewItem&, const QModelIndex& index) const override
  {
    auto editor = std::make_unique<ComboBox>(parent);
    editor->setEditable(true);
    editor->setInsertPolicy(QComboBox::NoInsert);
    // Project names tend to share a long prefix, and completing from the front alone means typing
    // all of it before the suggestion narrows to one. Match anywhere in the name instead, and
    // offer what matches in a popup -- an inline completion can only show a name that continues
    // what was typed, which a match found in the middle does not.
    auto& completer = *editor->completer();
    completer.setCompletionMode(QCompleter::PopupCompletion);
    completer.setFilterMode(Qt::MatchContains);
    completer.setCaseSensitivity(Qt::CaseInsensitive);
    for (const auto& project : m_time_sheet->project_model().projects()) {
      editor->addItem(project->name());
    }
    editor->addItem(no_project_label());
    return editor.release();
  }

  void setEditorData(QWidget* const editor, const QModelIndex& index) const override
  {
    auto& combo_box = dynamic_cast<QComboBox&>(*editor);
    if (const auto* const project = interval(index).project(); project != nullptr) {
      combo_box.setCurrentText(project->name());
    }
    combo_box.lineEdit()->selectAll();
  }

  void setModelData(QWidget* const editor, QAbstractItemModel* const model, const QModelIndex& index) const override
  {
    const auto& combo_box = dynamic_cast<QComboBox&>(*editor);
    const auto current_text = combo_box.currentText();
    const auto* const known = m_time_sheet->project_model().find(current_text);

    const Project* project = nullptr;
    if (known != nullptr) {
      project = known;
    } else if (current_text.isEmpty() || current_text == no_project_label()) {
      project = nullptr;
    } else if (QMessageBox::question(editor, QApplication::applicationDisplayName(),
                                     tr("There is no project '%1'. Do you want to create it?").arg(current_text),
                                     QMessageBox::Yes | QMessageBox::No)
               == QMessageBox::Yes)
    {
      // Creating the project and assigning it are one user action, so they share a macro: one
      // undo step, and one transaction.
      const auto macro = Application::undo_stack().start_macro(tr("Assign new project"));
      project = &create_project(current_text);
      Application::undo_stack().push(make_modify_interval_command(m_time_sheet->interval_model(), interval(index),
                                                                  project, &Interval::swap_project));
      return;
    } else {
      return;
    }
    Application::undo_stack().push(make_modify_interval_command(m_time_sheet->interval_model(), interval(index),
                                                                project, &Interval::swap_project));
  }

  void set_time_sheet(const TimeSheet* const time_sheet)
  {
    m_time_sheet = time_sheet;
  }

protected:
  void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override
  {
    QStyledItemDelegate::initStyleOption(option, index);
    ::init_style_selected(option, index);
  }

private:
  const TimeSheet* m_time_sheet = nullptr;
  PeriodDetailProxyModel& m_proxy_model;

  /** @brief The sentinel entry standing for "this interval belongs to no project". */
  [[nodiscard]] static QString no_project_label()
  {
    return tr("No Project");
  }

  [[nodiscard]] const Interval& interval(const QModelIndex& index) const
  {
    return *m_time_sheet->interval_model().interval(m_proxy_model.mapToSource(index).row());
  }

  [[nodiscard]] const Project& create_project(const QString& name) const
  {
    auto& project_model = m_time_sheet->project_model();
    auto new_project = std::make_unique<Project>(name, project_model.generate_color());
    auto& ref = *new_project;
    Application::undo_stack().push(::make<AddCommand>(project_model, std::move(new_project)));
    return ref;
  }
};

}  // namespace

PeriodDetailView::PeriodDetailView(QWidget* const parent)
  : AbstractPeriodView(parent)
  , m_table_view(::setup_ui_with_single_table_view(this))
  , m_proxy_model(std::make_unique<PeriodDetailProxyModel>())
  , m_ro_item_delegate(std::make_unique<ROItemDelegate>())
  , m_begin_end_delegate(std::make_unique<CallbackItemDelegate>(
        [this](const QModelIndex& index) { edit_date_time(m_proxy_model->mapToSource(index)); }))
  , m_project_delegate(std::make_unique<ProjectItemDelegate>(*m_proxy_model))
{
  init_context_menu_actions();
  m_table_view.setModel(m_proxy_model.get());
  m_table_view.setSelectionBehavior(QAbstractItemView::SelectRows);
  m_table_view.setSelectionMode(QAbstractItemView::SingleSelection);
  m_table_view.setItemDelegateForColumn(0, m_project_delegate.get());
  m_table_view.setItemDelegateForColumn(1, m_begin_end_delegate.get());
  m_table_view.setItemDelegateForColumn(2, m_begin_end_delegate.get());
  m_table_view.setItemDelegateForColumn(3, m_begin_end_delegate.get());
  m_table_view.setItemDelegateForColumn(4, m_ro_item_delegate.get());
  m_table_view.setSortingEnabled(true);
  m_table_view.sortByColumn(IntervalModel::begin_column, Qt::AscendingOrder);
  connect(m_table_view.selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex& index) {
    const auto source_index = m_proxy_model->mapToSource(index);
    if (!source_index.isValid()) {
      Q_EMIT current_interval_changed(nullptr);
      return;
    }
    const auto* const interval = time_sheet()->interval_model().interval(source_index.row());
    Q_EMIT current_interval_changed(interval);
  });
  connect(this, &QWidget::customContextMenuRequested, this,
          [this](const QPoint& pos) { show_table_context_menu(mapToGlobal(pos)); });
}

PeriodDetailView::~PeriodDetailView() = default;

const Interval* PeriodDetailView::current_interval() const
{
  if (const auto index = m_table_view.currentIndex(); index.isValid()) {
    const auto row = m_proxy_model->mapToSource(index).row();
    return time_sheet()->interval_model().interval(row);
  }
  return nullptr;
}

std::set<const Interval*> PeriodDetailView::selected_intervals() const
{
  std::set<const Interval*> selection;
  for (const auto& index : m_table_view.selectionModel()->selectedRows()) {
    const auto row = m_proxy_model->mapToSource(index).row();
    selection.insert(time_sheet()->interval_model().interval(row));
  }
  return selection;
}

void PeriodDetailView::set_model(const TimeSheet* time_sheet)
{
  m_proxy_model->set_source_model(time_sheet == nullptr ? nullptr : &time_sheet->interval_model());
  dynamic_cast<ProjectItemDelegate&>(*m_project_delegate).set_time_sheet(time_sheet);
  AbstractPeriodView::set_model(time_sheet);
}

void PeriodDetailView::set_period(const Period& period)
{
  m_proxy_model->set_period(period);
  dynamic_cast<CallbackItemDelegate&>(*m_begin_end_delegate).period_type = period.type();
  AbstractPeriodView::set_period(period);
  Q_EMIT period_changed(period);
}

void PeriodDetailView::invalidate()
{
  update();
}

void PeriodDetailView::init_context_menu_actions()
{
  const auto add_action = [this](const QString& label, const QKeySequence& shortcut, auto slot) {
    auto& action = *m_context_menu_actions.emplace_back(std::make_unique<QAction>(label));
    addAction(&action);
    action.setShortcut(shortcut);
    // Scoped to this view: the plan table claims Del too, and two window-scoped shortcuts on the
    // same key resolve as ambiguous, firing neither.
    action.setShortcutContext(Qt::WidgetWithChildrenShortcut);
    connect(&action, &QAction::triggered, this, slot);
  };
  add_action(tr("Delete"), QKeySequence(Qt::Key_Delete),
             [this] { delete_intervals(time_sheet()->interval_model(), selected_intervals()); });
  add_action(tr("Split"), Qt::CTRL | Qt::Key_Comma, [this] {
    if (const auto* const interval = current_interval(); interval != nullptr) {
      split_interval(time_sheet()->interval_model(), *interval);
    }
  });
}

void PeriodDetailView::show_table_context_menu(const QPoint& pos)
{
  QMenu menu;
  for (const auto& action : m_context_menu_actions) {
    menu.addAction(action.get());
  }
  menu.exec(pos);
}

void PeriodDetailView::edit_date_time(const QModelIndex& index)
{
  TimeRangeEditor e{this};
  const auto& interval = *time_sheet()->interval_model().interval(index.row());
  // Clicking the end column of a still-running interval means the user wants to end it: hand the
  // dialog an end of "now" so the field is filled in and editable, rather than a disabled one
  // they must first hunt down the checkbox to unlock.
  const auto ends_a_running_interval = !interval.end().isValid() && index.column() == IntervalModel::end_column;
  const auto end = ends_a_running_interval ? Application::current_date_time() : interval.end();
  e.set_range(interval.begin(), end);
  // Start on the field the user clicked. Must follow set_range, which decides whether the end is
  // enabled at all.
  if (index.column() == IntervalModel::end_column) {
    e.focus_end_time();
  } else if (index.column() == IntervalModel::begin_column) {
    e.focus_begin_time();
  }
  if (e.exec() != QDialog::Accepted) {
    return;
  }
  const auto macro = Application::undo_stack().start_macro(tr("Change interval"));
  Application::undo_stack().push(
      make_modify_interval_command(time_sheet()->interval_model(), interval, e.begin(), &Interval::swap_begin));
  Application::undo_stack().push(
      make_modify_interval_command(time_sheet()->interval_model(), interval, e.end(), &Interval::swap_end));
  Q_EMIT time_sheet()->interval_model().data_changed();
}
