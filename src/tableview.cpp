#include "tableview.h"
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QHeaderView>
#include <algorithm>
#include <numeric>
#include <spdlog/spdlog.h>

namespace
{

/** @brief The column that holds the name: the first one, and the one everything else gives to. */
constexpr auto name_column = 0;

/** @brief How much of a name stays readable before the window gives way rather than the table. */
constexpr auto readable_name_characters = 20;

/** @brief The width of a name worth reading, in the font the table is drawn in. */
[[nodiscard]] int readable_name_width(const QFontMetrics& metrics)
{
  return readable_name_characters * metrics.averageCharWidth();
}

/**
 * @brief The first bin takes whatever `total_size` leaves the others, and gives back what they
 *  are short of, down to `name_floor`. Every other bin keeps exactly what its content asks for.
 *
 * The bins beside the first hold things of a known size -- a date, a time of day, a count of
 * hours that never reaches three digits -- so slack does them no good and shrinking them only
 * loses a digit, while a name can use whatever it gets. Past the floor the view scrolls rather
 * than cutting every name down to nothing.
 */
[[nodiscard]] std::vector<int> distribute(const int total_size, const std::vector<int>& size_hints,
                                          const int name_floor)
{
  auto sizes = size_hints;
  if (sizes.empty()) {
    return sizes;
  }
  // Never past what the name itself asks for: a column of short names has nothing to give back.
  const auto floor = std::min(sizes.front(), name_floor);
  const auto required = std::accumulate(sizes.begin(), sizes.end(), 0);
  sizes.front() = std::max(floor, sizes.front() + total_size - required);
  return sizes;
}

}  // namespace

TableView::TableView(QWidget* parent) : QTableView(parent)
{
  horizontalHeader()->setSectionResizeMode(QHeaderView::Fixed);
  // A cell may need two lines -- the interval that runs past midnight shows both of its dates --
  // and the row has to grow for the second one to be visible at all.
  verticalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
}

void TableView::setModel(QAbstractItemModel* model)
{
  QTableView::setModel(model);
  if (model == nullptr) {
    return;
  }
  // Whatever changes the cells can change what the columns need, so every such signal recomputes.
  // Queued, because the hints come from the rows the view has laid out: it must see the change
  // first.
  const auto recompute = [this] { update_column_widths(); };
  connect(model, &QAbstractItemModel::modelReset, this, recompute, Qt::QueuedConnection);
  connect(model, &QAbstractItemModel::layoutChanged, this, recompute, Qt::QueuedConnection);
  connect(model, &QAbstractItemModel::dataChanged, this, recompute, Qt::QueuedConnection);
  connect(model, &QAbstractItemModel::rowsInserted, this, recompute, Qt::QueuedConnection);
  connect(model, &QAbstractItemModel::rowsRemoved, this, recompute, Qt::QueuedConnection);
  connect(model, &QAbstractItemModel::columnsInserted, this, recompute, Qt::QueuedConnection);
  connect(model, &QAbstractItemModel::columnsRemoved, this, recompute, Qt::QueuedConnection);
}

int TableView::readable_width() const
{
  if (model() == nullptr) {
    return 0;
  }
  // What the table is worth showing at: every column of known content in full, and enough of the
  // name column to tell two names apart. Deliberately not the widest name there is -- one long
  // name would turn into a claim on the whole window.
  const auto minimum_width = horizontalHeader()->minimumSectionSize();
  auto width = 2 * frameWidth();
  for (int column = 0; column < model()->columnCount(); ++column) {
    width += column == ::name_column ? ::readable_name_width(fontMetrics())
                                     : std::max(minimum_width, sizeHintForColumn(column));
  }
  return width;
}

QSize TableView::minimumSizeHint() const
{
  const auto base = QTableView::minimumSizeHint();
  return {std::max(base.width(), readable_width()), base.height()};
}

void TableView::update_column_widths()
{
  if (model() == nullptr) {
    return;
  }
  QAbstractScrollArea::updateGeometry();
  const auto column_count = model()->columnCount();
  std::vector<int> size_hints;
  size_hints.reserve(column_count);
  // The header refuses to make a section narrower than its minimum, so a hint below that one is
  // not what the column will end up with -- and the surplus has to be measured against what the
  // columns actually take, or the first one claims space that is already spent.
  const auto minimum_width = horizontalHeader()->minimumSectionSize();
  for (int i = 0; i < column_count; ++i) {
    size_hints.emplace_back(std::max(minimum_width, sizeHintForColumn(i)));
  }

  const auto sizes = ::distribute(maximumViewportSize().width(), size_hints, ::readable_name_width(fontMetrics()));
  for (int i = 0; i < static_cast<int>(sizes.size()); ++i) {
    setColumnWidth(i, sizes.at(i));
  }
  // The rows were measured against the widths the columns had before, and a cell wraps at a space
  // rather than overflow: "10:00 PM" in a column still sized for "9:00 AM" takes two lines, and
  // nothing measures the row again once the column has grown.
  resizeRowsToContents();
}

void TableView::resizeEvent(QResizeEvent* event)
{
  update_column_widths();
  QTableView::resizeEvent(event);
}

TableView& setup_ui_with_single_table_view(QWidget* const container)
{
  container->setLayout(new QHBoxLayout);
  container->layout()->setContentsMargins(0, 0, 0, 0);
  auto table_view = std::make_unique<TableView>();
  auto& ref = *table_view;
  container->layout()->addWidget(table_view.release());
  return ref;
}
