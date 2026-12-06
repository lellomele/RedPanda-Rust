#ifndef TEST_SERVICE_FAILURE_PATHS_H
#define TEST_SERVICE_FAILURE_PATHS_H
#include <QObject>
class TestServiceFailurePaths : public QObject {
    Q_OBJECT
private slots:
    void recovery_rejects_corrupt_inputs_without_replacing_state();
    void recovery_unicode_round_trip_and_many_documents();
    void recovery_coordinates_reject_bad_metadata();
    void open_journals_merge_only_after_successful_commit();
    void rejected_journal_is_archived_without_data_loss();
    void snippet_read_write_failure_is_transactional();
    void deterministic_malformed_library_corpus();
    void snippet_replacement_ranges_reject_unsupported_layouts();
    void diagnostic_handler_reinstall_restores_previous_handler();
    void native_crash_records_error_and_dump();
};
#endif
