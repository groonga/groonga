class TestGroongaWithoutDatabasePath < GroongaTestCase
  def test_table_create
    table_create_response = nil
    object_exist_response = nil
    groonga(database: false) do |external_process|
      table_create_response =
        external_process.run_command("table_create Users TABLE_HASH_KEY ShortText")
      object_exist_response =
        external_process.run_command("object_exist Users")
    end
    table_create_header, table_create_body = table_create_response
    _object_exist_header, object_exist_body = object_exist_response
    assert_equal([
                   0,
                   true,
                   true,
                 ],
                 [
                   table_create_header[0],
                   table_create_body,
                   object_exist_body,
                 ])
  end

  def test_table_create_path
    path = @tmp_dir + "users"
    table_create_response = nil
    object_exist_response = nil
    groonga(database: false) do |external_process|
      table_create_response =
        external_process.run_command("table_create Users TABLE_HASH_KEY " +
                                     "ShortText --path #{path}")
      object_exist_response =
        external_process.run_command("object_exist Users")
    end
    table_create_header, table_create_body = table_create_response
    _object_exist_header, object_exist_body = object_exist_response
    # The in-memory database doesn't use the local file system.
    assert_equal([
                   0,
                   true,
                   true,
                   false,
                 ],
                 [
                   table_create_header[0],
                   table_create_body,
                   object_exist_body,
                   path.exist?,
                 ])
  end

  def test_column_create_path
    path = @tmp_dir + "users.name"
    column_create_response = nil
    object_exist_response = nil
    groonga(database: false) do |external_process|
      external_process.run_command("table_create Users TABLE_HASH_KEY " +
                                   "ShortText")
      column_create_response =
        external_process.run_command("column_create Users name " +
                                     "COLUMN_SCALAR ShortText --path #{path}")
      object_exist_response =
        external_process.run_command("object_exist Users.name")
    end
    column_create_header, column_create_body = column_create_response
    _object_exist_header, object_exist_body = object_exist_response
    assert_equal([
                   0,
                   true,
                   true,
                   false,
                 ],
                 [
                   column_create_header[0],
                   column_create_body,
                   object_exist_body,
                   path.exist?,
                 ])
  end

  def test_object_warm
    object_warm_response = nil
    groonga(database: false) do |external_process|
      external_process.run_command("table_create Users TABLE_HASH_KEY " +
                                   "ShortText")
      object_warm_response =
        external_process.run_command("object_warm Users")
    end
    object_warm_header, object_warm_body = object_warm_response
    assert_equal([0, true],
                 [object_warm_header[0], object_warm_body])
  end
end
