# Copyright(C) 2014-2021  Sutou Kouhei <kou@clear-code.com>
# Copyright(C) 2020-2023  Horimoto Yasuhiro <horimoto@clear-code.com>
#
# This library is free software; you can redistribute it and/or
# modify it under the terms of the GNU Lesser General Public
# License as published by the Free Software Foundation; either
# version 2.1 of the License, or (at your option) any later version.
#
# This library is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
# Lesser General Public License for more details.
#
# You should have received a copy of the GNU Lesser General Public
# License along with this library; if not, write to the Free Software
# Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA

apache_arrow_repository = ENV["APACHE_ARROW_REPOSITORY"]
if apache_arrow_repository.nil?
  raise "Specify APACHE_ARROW_REPOSITORY environment variable"
end
require "#{apache_arrow_repository}/dev/tasks/linux-packages/package-task"

require_relative "launchpad-helper"
require_relative "repository-helper"

class PackagesGroongaOrgPackageTask < PackageTask
  include LaunchpadHelper
  include RepositoryHelper

  def define
    super
    define_source_task
    define_windows_task
    define_release_tasks
    define_ubuntu_tasks
  end

  private
  def detect_release_time
    release_time_env = ENV["RELEASE_TIME"]
    if release_time_env
      Time.parse(release_time_env).utc
    else
      Time.now.utc
    end
  end

  def define_apt_task
    namespace :apt do
      desc "Clean APT repositories"
      task :clean do
        rm_rf("#{apt_dir}/repositories")
      end
    end
    task apt: ["apt:clean"]
    super
  end

  def define_yum_task
    namespace :yum do
      desc "Clean Yum repositories"
      task :clean do
        rm_rf("#{yum_dir}/repositories")
      end
    end
    task yum: ["yum:clean"]
    super
  end

  def yum_build(console: false)
    super
    yum_keep_srpm_paths_for_compatibility
    yum_remove_srpm_from_non_primary_architectures
  end

  def yum_keep_srpm_paths_for_compatibility
    repositories_path = "#{yum_dir}/repositories"

    yum_targets.each do |target|
      distribution, version, architecture = split_target(target)

      # Rename SRPM directory only for the following distributions
      # to keep backward compatibility:
      #
      # * AlmaLinux 8
      # * AlmaLinux 9
      # * AlmaLinux 10
      # * Amazon Linux 2023
      #
      # They keep using source/SRPMS/*.src.rpm for SRPM path.
      case "#{distribution}-#{version}"
      when "almalinux-8",
           "almalinux-9",
           "almalinux-10",
           "amazon-linux-2023"
        next unless yum_primary_architecture?(architecture)
        distribution_path = "#{repositories_path}/#{distribution}/#{version}"
        backward_compatible_path = "#{distribution_path}/source/SRPMS"
        new_path = "#{distribution_path}/Source/Packages"
        mkdir_p(File.dirname(backward_compatible_path))
        mv(new_path, backward_compatible_path)
        rm_rf(File.dirname(new_path))
      else
        # Use SRPM path as-is for other distributions: Source/Packages/*.src.rpm
      end
    end
  end

  def yum_remove_srpm_from_non_primary_architectures
    repositories_path = "#{yum_dir}/repositories"
    yum_targets.each do |target|
      distribution, version, architecture = split_target(target)
      next if yum_primary_architecture?(architecture)
      srpm_path =
        "#{repositories_path}/#{distribution}/#{version}/Source/Packages"
      rm_rf(File.dirname(srpm_path))
    end
  end

  def yum_primary_architecture?(architecture)
    architecture.nil?
  end

  def enable_source?
    true
  end

  def source_dir
    "source"
  end

  def source_targets
    return [] unless enable_source?

    targets = (ENV["SOURCE_TARGETS"] || "").split(",")
    return targets unless targets.empty?

    source_targets_default
  end

  def define_source_task
    namespace :source do
      desc "Clean files for source"
      task :clean do
        rm_rf("#{source_dir}/repositories")
      end
    end
    desc "Release files for source"
    task source: ["source:clean"]
  end

  def enable_windows?
    true
  end

  def windows_dir
    "windows"
  end

  def windows_targets
    return [] unless enable_windows?

    targets = (ENV["WINDOWS_TARGETS"] || "").split(",")
    return targets unless targets.empty?

    windows_targets_default
  end

  def define_windows_task
    namespace :windows do
      desc "Clean files for Windows"
      task :clean do
        rm_rf("#{windows_dir}/repositories")
      end
    end
    desc "Release files for Windows"
    task windows: ["windows:clean"]

    namespace :windows do
      desc "Move old files on packages.groonga.org to GitHub Releases"
      task :redirect_to_github do
        windows_redirect_to_github
      end
    end
  end

  # Returns [[type, name, link_target], ...]. type is "-" for a
  # regular file and "l" for a symbolic link.
  def rsync_list(rsync_dir)
    entries = []
    output = IO.popen(["rsync", "--list-only", "--links",
                       "--no-human-readable", "#{rsync_dir}/"],
                      &:read)
    raise "failed to list: #{rsync_dir}" unless $?.success?
    output.each_line do |line|
      permissions, _size, _date, _time, name = line.chomp.split(" ", 5)
      type = permissions[0]
      next unless ["-", "l"].include?(type)
      name, link_target = name.split(" -> ", 2)
      entries << [type, name, link_target]
    end
    entries
  end

  def github_release_assets(tag)
    require "open3"
    output, error, status =
      Open3.capture3({"GH_TOKEN" => github_access_token},
                     "gh", "release", "view", tag,
                     "--repo", github_repository,
                     "--json", "assets")
    unless status.success?
      return nil if error.include?("release not found")
      raise "failed to get GitHub Release: #{tag}: #{error}"
    end
    JSON.parse(output)["assets"]
  end

  def github_asset_sha256(asset, download_dir)
    digest = asset["digest"]
    return digest.delete_prefix("sha256:") if digest
    path = "#{download_dir}/github-#{asset["name"]}"
    sh("curl", "--fail", "--silent", "--show-error", "--location",
       "--output", path,
       asset["url"])
    begin
      Digest::SHA256.file(path).hexdigest
    ensure
      rm_f(path)
    end
  end

  # Old Windows files are put on packages.groonga.org. We want to
  # put them on GitHub Releases to reduce disk usage on
  # packages.groonga.org like newer Windows files.
  #
  # This uploads #{@package}-X.Y.Z-* files on packages.groonga.org to
  # the corresponding GitHub Release if they don't exist or they are
  # different, adds Redirect to .htaccess and removes the files from
  # packages.groonga.org. Symbolic links to the moved files are
  # replaced with Redirect too.
  #
  # Use DRY_RUN=yes to only show what will be done. Use
  # VERSIONS=X.Y.Z,... to process only the specified versions.
  def windows_redirect_to_github
    require "digest/sha2"
    require "json"

    # Show our messages and outputs of external commands in order
    # even when stdout isn't a TTY.
    $stdout.sync = true
    dry_run = (ENV["DRY_RUN"] == "yes")
    target_versions = (ENV["VERSIONS"] || "").split(",")
    url_path_prefix = "/windows/#{@package}"
    rsync_dir = "#{repository_rsync_base_path}/windows/#{@package}"
    host, remote_dir = rsync_dir.split(":", 2)
    work_dir = "#{windows_dir}/tmp/redirect-to-github"
    rm_rf(work_dir)
    mkdir_p(work_dir)

    htaccess_path = "#{work_dir}/.htaccess"
    sh("rsync", "-av", "#{rsync_dir}/.htaccess", htaccess_path)
    htaccess_content = File.read(htaccess_path)
    file_pattern = /\A#{Regexp.escape(@package)}-(\d+\.\d+\.\d+)-/

    entries = rsync_list(rsync_dir)
    redirect_urls = {}
    entries.each do |type, name, _link_target|
      next unless type == "-"
      match_data = file_pattern.match(name)
      next if match_data.nil?
      version = match_data[1]
      next unless target_versions.empty? or target_versions.include?(version)

      tag = tag_name(version)
      assets = github_release_assets(tag)
      if assets.nil?
        puts("create release: #{tag}")
        unless dry_run
          sh({"GH_TOKEN" => github_access_token},
             "gh", "release", "create", tag,
             "--latest=false",
             "--notes", "",
             "--repo", github_repository,
             "--verify-tag")
        end
        assets = []
      end

      asset = assets.find {|a| a["name"] == name}
      path = "#{work_dir}/#{name}"
      if asset.nil? and dry_run
        puts("upload: #{name}: missing")
      else
        sh("rsync", "-av", "#{rsync_dir}/#{name}", path)
        begin
          if asset.nil?
            puts("upload: #{name}: missing")
            need_upload = true
          elsif github_asset_sha256(asset, work_dir) !=
                Digest::SHA256.file(path).hexdigest
            puts("upload: #{name}: different")
            need_upload = true
          else
            puts("same: #{name}")
            need_upload = false
          end
          if need_upload and not dry_run
            sh({"GH_TOKEN" => github_access_token},
               "gh", "release", "upload", tag, path,
               "--clobber",
               "--repo", github_repository)
          end
        ensure
          rm_f(path)
        end
      end
      redirect_urls[name] =
        "https://github.com/#{github_repository}/releases/download/" +
        "#{tag}/#{name}"
    end
    entries.each do |type, name, link_target|
      next unless type == "l"
      redirect_url = redirect_urls[File.basename(link_target)]
      next if redirect_url.nil?
      puts("symbolic link: #{name} -> #{link_target}")
      redirect_urls[name] = redirect_url
    end
    return if redirect_urls.empty?

    # Don't add Redirect for paths that already have Redirect such as
    # groonga-latest-x64-vs2022.zip. The existing Redirect is newer than
    # the symbolic link on packages.groonga.org.
    redirected_paths = []
    htaccess_content.each_line do |line|
      directive, path, = line.split(" ", 3)
      redirected_paths << path if directive == "Redirect"
    end
    File.open(htaccess_path, "a") do |htaccess|
      htaccess.puts unless htaccess_content.empty? or
                           htaccess_content.end_with?("\n")
      redirect_urls.each do |name, redirect_url|
        path = "#{url_path_prefix}/#{name}"
        next if redirected_paths.include?(path)
        htaccess.puts("Redirect #{path} #{redirect_url}")
      end
    end
    if dry_run
      puts("Updated .htaccess: #{htaccess_path}")
      return
    end
    # Update .htaccess before we remove files to avoid 404.
    sh("rsync", "-av", htaccess_path, "#{rsync_dir}/.htaccess")
    redirect_urls.keys.each_slice(100) do |names|
      sh("ssh", host,
         "rm", "-f", *names.collect {|name| "#{remote_dir}/#{name}"})
    end
  end

  def docker_image(os, architecture)
    "ghcr.io/#{github_repository}-package:#{super}"
  end

  def use_built_package?
    false
  end

  def github_repository
    raise NotImplementedError
  end

  def github_actions_workflow_file_name(target_namespace, target)
    raise NotImplementedError
  end

  def github_actions_artifact_name(target_namespace, target)
    raise NotImplementedError
  end

  def github_download_url(base_name)
    "https://github.com/#{github_repository}/releases/download/#{tag_name}/#{base_name}"
  end

  def github_access_token
    ENV["GITHUB_ACCESS_TOKEN"] || ENV["GH_TOKEN"]
  end

  def detect_built_package_url_github_actions(target_namespace,
                                              target,
                                              branch,
                                              artifact_name)
    require "octokit"
    client = Octokit::Client.new
    client.access_token = github_access_token
    workflow_file_name = github_actions_workflow_file_name(target_namespace,
                                                           target)
    workflow_runs_response = client.workflow_runs(github_repository,
                                                  workflow_file_name,
                                                  branch: branch)
    workflow_runs_response.workflow_runs.each do |workflow_run|
      artifacts_response = client.get(workflow_run.artifacts_url, per_page: 50)
      next if artifacts_response.total_count.zero?

      artifacts_response.artifacts.each do |artifact|
        if artifact.name == artifact_name
          return artifact.archive_download_url
        end
      end
    end
    message = "can't detect built package URL:"
    message << " target_namespace=<#{target_namespace.inspect}>"
    message << " target=<#{target.inspect}>"
    message << " branch=<#{branch.inspect}>"
    message << " workflow_file_name=<#{workflow_file_name.inspect}>"
    message << " artifact_name=<#{artifact_name.inspect}>"
    raise message
  end

  def built_package_url(target_namespace, target)
    raise NotImplementedError
  end

  def built_package_n_split_components
    0
  end

  def open_url(url, &block)
    if url.start_with?("https://api.github.com/")
      access_token = github_access_token
      URI(url).open("Authorization" => "token #{access_token}",
                    &block)
    else
      super
    end
  end

  def use_packages_groonga_org?(target_namespace)
    true
  end

  def download_repositories_dir(target_namespace)
    base_dir = __send__("#{target_namespace}_dir")
    case target_namespace
    when :source
      "#{base_dir}/repositories/source/#{@package}"
    when :windows
      "#{base_dir}/repositories/windows/#{@package}"
    else
      "#{base_dir}/repositories"
    end
  end

  def download_packages(target_namespace)
    base_dir = __send__("#{target_namespace}_dir")
    repositories_dir = download_repositories_dir(target_namespace)
    mkdir_p(repositories_dir)
    download_dir = "#{base_dir}/tmp/downloads/#{@version}"
    mkdir_p(download_dir)

    __send__("#{target_namespace}_targets").each do |target|
      branch = ENV["BRANCH"]
      if branch
        artifact_name = github_actions_artifact_name(target_namespace, target)
        url = detect_built_package_url_github_actions(target_namespace,
                                                      target,
                                                      branch,
                                                      artifact_name)
        download_path = "#{download_dir}/#{artifact_name}.zip"
        archive = download(url, download_path)
      else
        url = built_package_url(target_namespace, target)
        archive = download(url, download_dir)
      end
      case target_namespace
      when :apt, :yum
        cd(repositories_dir) do
          case File.extname(archive)
          when ".zip"
            sh("unzip", "-o", archive)
          else
            sh("tar",
               "xf", archive,
               "--strip-components=#{built_package_n_split_components}")
          end
        end
      when :source
        cd(repositories_dir) do
          cp(archive, ".")
          archive_base_name = File.basename(archive)
          sh("gpg",
             "--local-user", repository_gpg_key_ids[0],
             "--armor",
             "--detach-sign",
             archive_base_name)
          latest_link_base_name = archive_base_name.gsub(@version, "latest")
          ln_sf(archive_base_name, latest_link_base_name)
        end
      when :windows
        cd(repositories_dir) do
          cp(archive, ".")
          archive_base_name = File.basename(archive)
          latest_link_base_name = archive_base_name.gsub(@version, "latest")
          ln_sf(archive_base_name, latest_link_base_name)
        end
      end
    end

    download_htaccess(target_namespace)
  end

  def download_htaccess(target_namespace)
    case target_namespace
    when :source, :windows
      return unless use_packages_groonga_org?(target_namespace)
      repositories_dir = download_repositories_dir(target_namespace)
      mkdir_p(repositories_dir)
      rsync_dir =
        "#{repository_rsync_base_path}/#{target_namespace}/#{@package}/"
      sh("rsync",
         "-av",
         "--include=.htaccess",
         "--exclude=*",
         rsync_dir,
         "#{repositories_dir}/")
    end
  end

  def prepare(target_namespace)
    case target_namespace
    when :windows, :source
      return unless use_packages_groonga_org?(target_namespace)

      repositories_dir = download_repositories_dir(target_namespace)
      mkdir_p(repositories_dir)

      htaccess_path = "#{repositories_dir}/.htaccess"
      if File.exist?(htaccess_path)
        htaccess_content = File.read(htaccess_path)
      else
        htaccess_content = ""
      end
      targets = __send__("#{target_namespace}_targets")
      latest_targets = targets.collect do |target|
        "/#{target_namespace}/#{@package}/#{target.gsub(@version, "latest")}"
      end
      File.open(htaccess_path, "w") do |htaccess|
        htaccess_content.each_line do |line|
          # Keep Redirect for old -latest files such as
          # groonga-latest-x64-vs2019.zip.
          _, redirect_target, = line.split(" ", 3)
          redirect_target = redirect_target&.delete_suffix(".asc")
          htaccess.puts(line) unless latest_targets.include?(redirect_target)
        end
        targets.each do |target|
          redirect_url = built_package_url(target_namespace, target)
          [
            target,
            target.gsub(@version, "latest")
          ].each do |redirect_target_file|
            redirect_target =
              "/#{target_namespace}/#{@package}/#{redirect_target_file}"
            htaccess.puts("Redirect #{redirect_target} #{redirect_url}")
            if target_namespace == :source
              htaccess.puts("Redirect #{redirect_target}.asc #{redirect_url}.asc")
            end
          end
        end
      end
    end
  end

  def tag_name(version=@version)
    version
  end

  def release(target_namespace)
    base_dir = __send__("#{target_namespace}_dir")
    repositories_dir = "#{base_dir}/repositories"
    destination = "#{repository_rsync_base_path}/"
    rsync_options = ["-av"]
    case target_namespace
    when :source
      sh({"GH_TOKEN" => github_access_token},
         "gh",
         "release",
         "upload",
         tag_name,
         "--clobber",
         "--repo", github_repository,
         *Dir.glob("#{repositories_dir}/#{target_namespace}/#{@package}/*.asc"))
      rsync_options << "--exclude=*.asc"
      rsync_options << "--exclude=*.tar.gz"
      rsync_options << "--exclude=*.zip"
    when :windows
    else
      rsync_options << "--exclude=*.buildinfo"
      rsync_options << "--exclude=*.changes"
      destination << "incoming/"
    end

    return unless use_packages_groonga_org?(target_namespace)
    sh("rsync",
       *rsync_options,
       "#{repositories_dir}/",
       destination)
  end

  def define_release_tasks
    [:apt, :yum, :source, :windows].each do |target_namespace|
      tasks = []
      namespace target_namespace do
        enabled = __send__("enable_#{target_namespace}?")
        if use_built_package?
          target_task = Rake.application[target_namespace]
          target_task.prerequisites.delete("#{target_namespace}:build")
          desc "Download #{target_namespace} packages"
          task :download do
            download_packages(target_namespace) if enabled
          end
          tasks << "#{target_namespace}:download"
        end

        desc "Prepare #{target_namespace} packages"
        task :prepare do
          prepare(target_namespace) if enabled
        end
        tasks << "#{target_namespace}:prepare"

        desc "Release #{target_namespace} packages"
        task :release do
          release(target_namespace) if enabled
        end
        tasks << "#{target_namespace}:release"
      end
      task target_namespace => tasks
    end
  end

  def dput_configuration_name
    ENV["DPUT_CONFIGURATION_NAME"] || "groonga-ppa"
  end

  def dput_incoming
    ENV["DPUT_INCOMING"] || "~groonga/ppa/ubuntu/"
  end
end
