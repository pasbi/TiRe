#include "mainwindow.h"

#include "application.h"
#include "db/sqltimesheetrepository.h"
#include "timesheet.h"
#include "views/perioddetailview.h"

#include <QApplication>
#include <QSplitter>
#include <QTabWidget>
#include <QTemporaryDir>
#include <array>
#include <gtest/gtest.h>

/**
 * The window is responsive: it drops what it can do without before it lets the interval table
 * shrink past the point where a project name can be read.
 */
namespace
{

class MainWindowTest : public ::testing::Test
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
    m_window = std::make_unique<MainWindow>(Application::sql_repository().load());
    m_window->show();
    m_splitter = m_window->findChild<QSplitter*>();
    m_tabs = m_window->findChild<QTabWidget*>();
    m_plan_view = m_window->findChild<QWidget*>(QStringLiteral("plan_view"));
    m_detail = m_window->findChild<PeriodDetailView*>();
    ASSERT_NE(nullptr, m_splitter);
    ASSERT_NE(nullptr, m_tabs);
    ASSERT_NE(nullptr, m_plan_view);
    ASSERT_NE(nullptr, m_detail);
    widen();
  }

  void TearDown() override
  {
    m_window.reset();
  }

  /** @brief Gives the splitter @p width, whatever the window puts around it. */
  void resize_splitter_to(const int width) const
  {
    m_window->resize(width + m_window->width() - m_splitter->width(), window_height);
    QApplication::processEvents();
  }

  /** @brief Opens the window up far beyond what every pane needs. */
  void widen() const
  {
    resize_splitter_to(everything_width() + generous_margin);
  }

  [[nodiscard]] int handle_width() const
  {
    return m_splitter->handleWidth();
  }

  /** @brief The width the table refuses to be laid out below. */
  [[nodiscard]] int table_width() const
  {
    return m_detail->minimumSizeHint().width();
  }

  [[nodiscard]] int summary_width() const
  {
    return m_plan_view->minimumSizeHint().width() + handle_width();
  }

  [[nodiscard]] int tabs_width() const
  {
    return m_tabs->minimumSizeHint().width() + handle_width();
  }

  [[nodiscard]] int everything_width() const
  {
    return table_width() + summary_width() + tabs_width();
  }

  [[nodiscard]] int shown_table_width() const
  {
    return m_splitter->widget(period_detail_pane)->width();
  }

  static constexpr auto period_detail_pane = 1;
  static constexpr auto window_height = 600;
  static constexpr auto generous_margin = 800;

  std::unique_ptr<MainWindow> m_window;
  QSplitter* m_splitter = nullptr;
  QTabWidget* m_tabs = nullptr;
  QWidget* m_plan_view = nullptr;
  PeriodDetailView* m_detail = nullptr;
};

}  // namespace

TEST_F(MainWindowTest, ShowsEveryPaneWhenThereIsRoom)
{
  EXPECT_FALSE(m_plan_view->isHidden());
  EXPECT_FALSE(m_tabs->isHidden());
  EXPECT_GE(shown_table_width(), table_width()) << "the table must not be squeezed while everything fits";
}

TEST_F(MainWindowTest, DropsTheTabsWhenTheRoomRunsOut)
{
  resize_splitter_to(table_width() + summary_width() + tabs_width() / 2);

  EXPECT_TRUE(m_tabs->isHidden()) << "the tabs are the pane the window can do without";
  EXPECT_GE(shown_table_width(), table_width()) << "dropping them was supposed to buy the table this";
}

TEST_F(MainWindowTest, KeepsTheSummaryHoweverNarrowItGets)
{
  // Narrower than the window will go: the resize is clamped, and what it is clamped to still has
  // the summary in it.
  resize_splitter_to(1);

  EXPECT_FALSE(m_plan_view->isHidden()) << "the summary stays, whatever else goes";
  EXPECT_TRUE(m_tabs->isHidden());
  EXPECT_GE(shown_table_width(), table_width());
}

TEST_F(MainWindowTest, TakesTheTabsBackWhenTheRoomReturns)
{
  resize_splitter_to(1);
  ASSERT_TRUE(m_tabs->isHidden());

  // Still a hair too narrow for them: they must not come back half squeezed.
  resize_splitter_to(table_width() + summary_width() + tabs_width() / 2);
  EXPECT_TRUE(m_tabs->isHidden()) << "the tabs come back only once they fit whole";
  EXPECT_FALSE(m_plan_view->isHidden());

  widen();
  EXPECT_FALSE(m_tabs->isHidden());
  EXPECT_FALSE(m_plan_view->isHidden());
}
