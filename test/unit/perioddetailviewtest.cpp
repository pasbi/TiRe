#include "views/perioddetailview.h"

#include "application.h"
#include "db/sqltimesheetrepository.h"
#include "interval.h"
#include "intervalmodel.h"
#include "period.h"
#include "projectmodel.h"
#include "tableview.h"
#include "timesheet.h"

#include <QApplication>
#include <QTemporaryDir>
#include <array>
#include <gtest/gtest.h>

/** The date column, where an interval that runs past midnight has two dates to show. */
namespace
{

class PeriodDetailViewTest : public ::testing::Test
{
protected:
  static void SetUpTestSuite()
  {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    static QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    static const auto db_argument =
        QStringLiteral("--database=%1").arg(directory.filePath(QStringLiteral("tire.db"))).toStdString();
    static auto arg0 = std::string{"tire-test"};
    static std::array argv{arg0.data(), const_cast<char*>(db_argument.c_str()), static_cast<char*>(nullptr)};
    static auto argc = 2;
    static auto* const application = new Application{argc, argv.data()};
    const auto result = application->open_database();
    ASSERT_TRUE(result.ok) << result.message.toStdString();
  }

  void SetUp() override
  {
    m_time_sheet = Application::sql_repository().load();
    m_view = std::make_unique<PeriodDetailView>();
    m_view->set_model(m_time_sheet.get());
    m_view->set_period(Period{m_day, Period::Type::Day});
    m_view->resize(800, 400);
    m_view->show();
    m_table_view = m_view->findChild<TableView*>();
    ASSERT_NE(nullptr, m_table_view);
  }

  void TearDown() override
  {
    m_view.reset();
    for (auto* const interval : m_time_sheet->interval_model().intervals()) {
      m_time_sheet->interval_model().extract(*interval);
    }
    m_time_sheet.reset();
  }

  void add_interval(const QDateTime& begin, const QDateTime& end = {}) const
  {
    auto interval = std::make_unique<Interval>(nullptr);
    interval->swap_begin(begin);
    interval->swap_end(end);
    m_time_sheet->interval_model().add(std::move(interval));
    QApplication::processEvents();
  }

  /** @brief The row showing the interval that begins at @p time, whatever the sorting does. */
  [[nodiscard]] int row_beginning_at(const QTime& time) const
  {
    const auto& model = *m_table_view->model();
    for (int row = 0; row < model.rowCount(); ++row) {
      if (model.index(row, IntervalModel::begin_column).data().toTime() == time) {
        return row;
      }
    }
    return -1;
  }

  [[nodiscard]] int date_column_width() const
  {
    return m_table_view->columnWidth(IntervalModel::date_column);
  }

  const QDate m_day{2026, 4, 7};
  std::unique_ptr<TimeSheet> m_time_sheet;
  std::unique_ptr<PeriodDetailView> m_view;
  TableView* m_table_view = nullptr;
};

}  // namespace

TEST_F(PeriodDetailViewTest, BreaksTheSecondDateOntoItsOwnLine)
{
  const auto ordinary = QTime{9, 0};
  const auto past_midnight = QTime{22, 0};
  add_interval(QDateTime{m_day, ordinary}, QDateTime{m_day, QTime{17, 0}});
  const auto one_date_width = date_column_width();
  const auto one_line_height = m_table_view->rowHeight(row_beginning_at(ordinary));

  add_interval(QDateTime{m_day, past_midnight}, QDateTime{m_day.addDays(1), QTime{2, 0}});
  const auto spanning_row = row_beginning_at(past_midnight);
  ASSERT_NE(-1, spanning_row);

  // All the second date costs the column is the dash that stays behind on the first line -- not
  // the second date's own width, which is what putting the two side by side would have cost.
  const auto dash_width = m_table_view->fontMetrics().horizontalAdvance(QStringLiteral(" -"));
  EXPECT_LE(date_column_width(), one_date_width + dash_width) << "two dates must not widen the column much";
  EXPECT_GT(m_table_view->rowHeight(spanning_row), one_line_height) << "the second date needs a second line";
  EXPECT_EQ(one_line_height, m_table_view->rowHeight(row_beginning_at(ordinary)))
      << "and the rows showing one date stay as they were";
}

TEST_F(PeriodDetailViewTest, LeavesARunningIntervalOnOneLine)
{
  const auto ordinary = QTime{9, 0};
  const auto running = QTime{22, 0};
  add_interval(QDateTime{m_day, ordinary}, QDateTime{m_day, QTime{17, 0}});
  const auto one_line_height = m_table_view->rowHeight(row_beginning_at(ordinary));

  // No end yet, so there is no second date -- and nothing to spend a second line on.
  add_interval(QDateTime{m_day, running});

  EXPECT_EQ(one_line_height, m_table_view->rowHeight(row_beginning_at(running)));
}
