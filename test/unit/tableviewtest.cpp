#include "tableview.h"

#include <QApplication>
#include <QHeaderView>
#include <QStandardItemModel>
#include <array>
#include <gtest/gtest.h>

namespace
{

/** @brief QTableView keeps the content width of a column to itself; the test needs to see it. */
class ProbeTableView : public TableView
{
public:
  using TableView::sizeHintForColumn;
};

class TableViewTest : public ::testing::Test
{
protected:
  static void SetUpTestSuite()
  {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    static auto arg0 = std::string{"tire-test"};
    static std::array argv{arg0.data(), static_cast<char*>(nullptr)};
    static auto argc = 1;
    static auto* const application = new QApplication{argc, argv.data()};
    Q_UNUSED(application)
  }

  /** @brief A table whose first column has far more to show than the other two. */
  void show_table(const QString& first_cell)
  {
    m_model.setRowCount(1);
    m_model.setColumnCount(3);
    m_model.setItem(0, 0, new QStandardItem{first_cell});
    m_model.setItem(0, 1, new QStandardItem{QStringLiteral("9:00")});
    m_model.setItem(0, 2, new QStandardItem{QStringLiteral("17:00")});
    m_view.setModel(&m_model);
    m_view.show();
    m_view.resize(800, 400);
    QApplication::processEvents();
  }

  /** @brief What a column of known content ends up with: its content, or the header's floor. */
  [[nodiscard]] int wanted_width(const int column) const
  {
    return std::max(m_view.horizontalHeader()->minimumSectionSize(), m_view.sizeHintForColumn(column));
  }

  QStandardItemModel m_model;
  ProbeTableView m_view;
};

}  // namespace

TEST_F(TableViewTest, EveryColumnIsWideEnoughForItsContent)
{
  show_table(QStringLiteral("A project whose name is far longer than any time of day"));
  // Room for all of it whatever font the platform draws in: a view too narrow for the name cuts
  // it short on purpose, which is a different test.
  auto wanted = 0;
  for (int column = 0; column < m_model.columnCount(); ++column) {
    wanted += wanted_width(column);
  }
  m_view.resize(2 * wanted, 400);
  QApplication::processEvents();

  for (int column = 0; column < m_model.columnCount(); ++column) {
    EXPECT_GE(m_view.columnWidth(column), m_view.sizeHintForColumn(column))
        << "column " << column << " cuts its content short";
  }
}

TEST_F(TableViewTest, TheFirstColumnTakesAllTheSlack)
{
  show_table(QStringLiteral("A project whose name is far longer than any time of day"));

  auto claimed = 0;
  for (int column = 1; column < m_model.columnCount(); ++column) {
    EXPECT_EQ(wanted_width(column), m_view.columnWidth(column))
        << "column " << column << " shows something of a known size and gains nothing from slack";
    claimed += m_view.columnWidth(column);
  }
  EXPECT_EQ(m_view.maximumViewportSize().width() - claimed, m_view.columnWidth(0))
      << "everything left over belongs to the name";
}

TEST_F(TableViewTest, TheColumnsFillTheViewport)
{
  show_table(QStringLiteral("short"));

  auto total = 0;
  for (int column = 0; column < m_model.columnCount(); ++column) {
    total += m_view.columnWidth(column);
  }
  EXPECT_EQ(m_view.maximumViewportSize().width(), total) << "no gap at the right edge";
}

TEST_F(TableViewTest, AColumnOfKnownContentGrowsWithIt)
{
  show_table(QStringLiteral("short"));
  const auto narrow_width = m_view.columnWidth(1);
  const auto name_width = m_view.columnWidth(0);

  m_model.setItem(0, 1, new QStandardItem{QStringLiteral("9:00 - 17:00, give or take")});
  QApplication::processEvents();

  EXPECT_GT(m_view.columnWidth(1), narrow_width) << "longer content must widen its column";
  EXPECT_LT(m_view.columnWidth(0), name_width) << "and it must come out of the name's slack";
}

TEST_F(TableViewTest, ARowIsMeasuredAgainstTheColumnsItEndsUpWith)
{
  // A row is measured when its content changes, the columns are widened for that content only
  // afterwards. Text that can wrap -- "10:00 PM", where "9:00 AM" stood -- must not leave the row
  // two lines tall for a column that has room for it by then.
  show_table(QStringLiteral("short"));
  const auto one_line_height = m_view.rowHeight(0);

  m_model.setItem(0, 1, new QStandardItem{QStringLiteral("10:00 PM")});
  QApplication::processEvents();
  ASSERT_GE(m_view.columnWidth(1), m_view.sizeHintForColumn(1));
  EXPECT_EQ(one_line_height, m_view.rowHeight(0));

  m_model.insertRow(1, {new QStandardItem{QStringLiteral("short")}, new QStandardItem{QStringLiteral("10:00:00 PM")},
                        new QStandardItem{QStringLiteral("17:00")}});
  QApplication::processEvents();
  ASSERT_GE(m_view.columnWidth(1), m_view.sizeHintForColumn(1));
  EXPECT_EQ(one_line_height, m_view.rowHeight(1));
}

TEST_F(TableViewTest, TheNameShrinksToAReadableWidthAndNoFurther)
{
  show_table(QStringLiteral("A project whose name is far longer than any time of day"));
  auto claimed = 0;
  for (int column = 1; column < m_model.columnCount(); ++column) {
    claimed += wanted_width(column);
  }
  const auto floor = m_view.readable_width() - claimed - 2 * m_view.frameWidth();

  m_view.resize(m_view.readable_width() / 2, 400);
  QApplication::processEvents();

  for (int column = 1; column < m_model.columnCount(); ++column) {
    EXPECT_EQ(wanted_width(column), m_view.columnWidth(column))
        << "column " << column << " loses a digit by shrinking, so it does not";
  }
  EXPECT_EQ(floor, m_view.columnWidth(0)) << "the name gives up space down to a readable width, then stops";
}

TEST_F(TableViewTest, ALineBreakKeepsTheColumnNarrowAndGrowsTheRow)
{
  // How the rare interval that runs past midnight shows both its dates without making every other
  // row's date column twice as wide as the one date it holds.
  show_table(QStringLiteral("01.01. - 02.01."));
  const auto one_line_width = m_view.sizeHintForColumn(0);
  const auto one_line_height = m_view.rowHeight(0);

  m_model.setItem(0, 0, new QStandardItem{QStringLiteral("01.01. -\n02.01.")});
  QApplication::processEvents();

  EXPECT_LT(m_view.sizeHintForColumn(0), one_line_width) << "the break must narrow the column";
  EXPECT_GT(m_view.rowHeight(0), one_line_height) << "the second line must be given room";
}
